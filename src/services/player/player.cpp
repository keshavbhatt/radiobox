#include "services/player/player.h"

#include "services/player/equalizer.h"
#include "services/player/mpv_handle.h"
#include "services/player/player_logging.h"
#include "services/player/playlist.h"
#include "services/player/song_title.h"
#include "services/player/sound_chain.h"
#include "services/player/visualizer.h"

#include <QCoreApplication>
#include <QRegularExpression>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace radiobox::services {

namespace {

constexpr int kStationFadeMs = 250;
constexpr int kStationFadeInMs = 400;

/// The nearest usual bitrate, so a measured 127.6 kbps shows as 128.
int usualBitrate(double kbps)
{
    static constexpr std::array kUsual{8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};
    if (kbps <= 0) {
        return 0;
    }
    if (kbps > 340) {
        return int(kbps + 0.5);
    }
    return *std::ranges::min_element(kUsual, {}, [kbps](int usual) { return std::abs(usual - kbps); });
}

QString codecName(const QString& codec, const QString& profile)
{
    const QString lower = codec.toLower();
    if (lower == u"aac" && profile.contains(u"HE", Qt::CaseInsensitive)) {
        return u"HE-AAC"_s;
    }
    if (lower.startsWith(u"mp3")) {
        return u"MP3"_s;
    }
    return codec.toUpper();
}

} // namespace

Player::Player(QObject* parent)
    : QObject(parent)
    , m_mpv(new MpvHandle(this))
    , m_equalizer(new Equalizer(this))
    , m_resolver(new StreamResolver(this))
    , m_hls(new StreamResolver(this))
    , m_filler(std::make_unique<RepeatedTitleFilter>())
    , m_clientName(QCoreApplication::applicationName().toUtf8())
{
    qRegisterMetaType<Station>();
    qRegisterMetaType<SongInfo>();
    qRegisterMetaType<StreamFacts>();
    qRegisterMetaType<Player::State>();

    m_retryTimer.setSingleShot(true);
    connect(&m_retryTimer, &QTimer::timeout, this, &Player::startCandidate);
    m_connectTimer.setSingleShot(true);
    connect(&m_connectTimer, &QTimer::timeout, this, [this] { attemptFailed(u"no sound in time"_s, Failure::NoAnswer); });
    m_stallTimer.setSingleShot(true);
    connect(&m_stallTimer, &QTimer::timeout, this, [this] {
        if (m_state == State::Playing) {
            m_stalled = true;
            setState(State::Reconnecting);
            m_connectTimer.start(m_retry.connectTimeoutMs);
        }
    });

    connect(m_resolver, &StreamResolver::resolved, this, [this](const QUrl& playlist, const QList<QUrl>& streams) {
        // The playlist's streams take its place among the candidates.
        const qsizetype at = m_candidates.indexOf(playlist);
        if (at < 0) {
            return;
        }
        if (streams == QList<QUrl>{playlist} && m_byContent.contains(playlist)) {
            if (m_hlsUrls.contains(playlist)) {
                // HLS without the name: played again with the references it needs.
                load(playlist);
                return;
            }
            // Looked at because mpv could not read it, and it is no playlist either.
            attemptFailed(u"the address gives no sound mpv can read"_s, Failure::NotSound);
            return;
        }
        m_candidates.removeAt(at);
        // Addresses already among the candidates (the one that just failed, or one named twice)
        // are skipped and take no place, so the next goes right after the last one put in.
        qsizetype into = at;
        for (const QUrl& stream : streams) {
            if (!m_candidates.contains(stream)) {
                m_candidates.insert(into++, stream);
            }
        }
        if (m_streamIndex < m_candidates.size()) {
            load(m_candidates.at(m_streamIndex));
        }
    });
    connect(m_resolver, &StreamResolver::failed, this,
            [this](const QUrl&, const QString& reason, StreamResolver::Error error) {
                attemptFailed(reason, error == StreamResolver::Error::Refused    ? Failure::Refused
                                      : error == StreamResolver::Error::Gone     ? Failure::Gone
                                      : error == StreamResolver::Error::NoStream ? Failure::NotSound
                                                                                 : Failure::NoAnswer);
            });
    connect(m_hls, &StreamResolver::variantChosen, this, &Player::onHlsVariant);
    connect(m_resolver, &StreamResolver::hlsFound, this, [this](const QUrl& url) {
        if (!m_hlsUrls.contains(url)) {
            m_hlsUrls.append(url);
        }
    });
}

Player::~Player()
{
    // The render context must go before the player it belongs to.
    delete m_visualizer;
    m_visualizer = nullptr;
}

void Player::ensureStarted()
{
    if (m_started) {
        return;
    }
    m_started = true;
    QByteArray userAgent = m_userAgent;
    if (userAgent.isEmpty()) {
        userAgent = m_clientName + '/' + QCoreApplication::applicationVersion().toUtf8();
    }
    MpvHandle::Options options{
        {"config", "no"},
        {"terminal", "no"},
        {"idle", "yes"},
        // The packages' libmpv is built without scripting, so it has neither option: "?" sets
        // an option only where the build has it.
        {"?ytdl", "no"},
        {"?load-scripts", "no"},
        // mpv's own scripts (stats, console, menus) have no use without its window.
        {"?load-stats-overlay", "no"},
        {"?load-console", "no"},
        {"?load-select", "no"},
        {"?load-positioning", "no"},
        {"?load-commands", "no"},
        {"?load-context-menu", "no"},
        {"?load-auto-profiles", "no"},
        {"input-default-bindings", "no"},
        {"audio-display", "no"},
        {"vid", "no"},
        {"sid", "no"},
        // Pictures exist only for the visualizer, which renders them itself.
        {"vo", "libmpv"},
        {"gapless-audio", "no"},
        {"prefetch-playlist", "no"},
        {"volume-max", "100"},
        {"volume-gain-max", "20"},
        {"network-timeout", "10"},
        // Playlists are opened here (StreamResolver), not by mpv, which first waits for 8 KiB
        // of every stream to see whether it is one: a second and more on a light stream. HLS
        // needs them to read its pieces, so its loads turn them back on.
        {"access-references", "no"},
        // A tenth of a second of sound tells FFmpeg what a stream is; its default half second
        // is waited for on a stream that sends no burst at the start.
        {"demuxer-lavf-analyzeduration", "0.1"},
        {"stream-lavf-o", "reconnect=1,reconnect_streamed=1,reconnect_delay_max=2"},
        // Titles are decoded here (UTF-8, else Windows-1252), not guessed by mpv.
        {"metadata-codepage", "utf-8"},
        {"user-agent", userAgent},
        {"audio-client-name", m_clientName},
        {"cache", "yes"},
        {"demuxer-max-bytes", "16MiB"},
        {"demuxer-max-back-bytes", "4MiB"},
        {"cache-pause-initial", m_buffer == Buffer::Long ? "yes" : "no"},
        {"cache-pause-wait", m_buffer == Buffer::Short ? "0.5" : m_buffer == Buffer::Long ? "5" : "2"},
    };
    if (!m_audioOutput.isEmpty()) {
        options.append({"ao", m_audioOutput.toUtf8()});
    }
    if (!m_mpv->create(options)) {
        m_error = m_mpv->errorText();
        qCWarning(lcPlayer) << "player not available:" << m_error;
        return;
    }
    m_resolver->setUserAgent(userAgent);
    m_hls->setUserAgent(userAgent);
    m_sound = new SoundChain(m_mpv, m_equalizer, this);
    connect(m_sound, &SoundChain::fadeFinished, this, &Player::fadeFinished);
    connect(m_mpv, &MpvHandle::propertyChanged, this, &Player::onProperty);
    connect(m_mpv, &MpvHandle::playbackRestarted, this, &Player::onPlaybackRestarted);
    // A file starting is the one asked for after the halt: what mpv says is of it again.
    connect(m_mpv, &MpvHandle::fileStarted, this, [this] { m_halted = false; });
    connect(m_mpv, &MpvHandle::fileEnded, this, &Player::onEnded);
    connect(m_mpv, &MpvHandle::logMessage, this, [this](const QString& level, const QString& prefix, const QString& text) {
        qCDebug(lcPlayer).noquote() << "mpv" << level << prefix << text;
        onLog(prefix, text);
    });
    m_mpv->requestLog("warn");
    for (const char* name : {"metadata", "current-tracks/audio", "audio-params", "audio-bitrate", "paused-for-cache",
                             "audio-device-list", "core-idle", "idle-active"}) {
        m_mpv->observe(name, qstrcmp(name, "metadata") == 0);
    }
    // The visualizer's render context must exist before a file with its graph loads.
    m_visualizer = new Visualizer(m_mpv, this);
    m_visualizer->prepare();
}

void Player::setVisualizerGraph(bool on)
{
    m_graphWanted = on;
}

bool Player::isAvailable() const
{
    const_cast<Player*>(this)->ensureStarted();
    return m_mpv->isValid();
}

void Player::setAudioOutput(const QString& name)
{
    m_audioOutput = name;
}

void Player::setClientName(const QString& name, const QString& version)
{
    m_clientName = name.toUtf8();
    m_userAgent = name.toUtf8() + '/' + version.toUtf8();
}

void Player::setBuffer(Buffer buffer)
{
    m_buffer = buffer;
    if (m_mpv->isValid()) {
        m_mpv->setProperty("cache-pause-initial", buffer == Buffer::Long);
        m_mpv->setProperty("cache-pause-wait",
                           buffer == Buffer::Short ? 0.5 : buffer == Buffer::Long ? 5.0 : 2.0);
    }
}

Visualizer* Player::visualizer()
{
    ensureStarted();
    if (m_visualizer == nullptr) {
        m_visualizer = new Visualizer(m_mpv, this);
    }
    return m_visualizer;
}

QUrl Player::currentUrl() const
{
    return m_streamIndex < m_candidates.size() ? m_candidates.at(m_streamIndex) : QUrl();
}

void Player::setState(State state)
{
    if (state == m_state) {
        return;
    }
    qCDebug(lcPlayer) << "state" << m_state << "->" << state;
    m_state = state;
    if (m_sound != nullptr) {
        m_sound->setSounding(state == State::Playing);
    }
    Q_EMIT stateChanged(state);
}

void Player::playRampingUp(const Station& station, int rampMs)
{
    m_nextRampMs = std::max(rampMs, 1);
    play(station);
}

void Player::play(const Station& station)
{
    const int rampMs = std::exchange(m_nextRampMs, 0);
    ensureStarted();
    if (!m_mpv->isValid() || !station.isValid()) {
        qCWarning(lcPlayer) << "cannot play" << station.name << m_error;
        return;
    }
    const bool wasSounding = m_state == State::Playing;
    halt();
    reportLoudness();
    m_station = station;
    m_candidates.clear();
    QList<StationStream> streams = station.streams;
    if (m_preferLight) {
        std::ranges::stable_sort(streams, {}, [](const StationStream& s) {
            return s.bitrateKbps > 0 ? s.bitrateKbps : std::numeric_limits<int>::max();
        });
    }
    for (const StationStream& stream : std::as_const(streams)) {
        // A station's address comes from the directory or a list someone shared: a stream
        // address, never a file of this computer or one of mpv's own kinds.
        if (playlist::isStreamUrl(stream.url) && !m_candidates.contains(stream.url)) {
            m_candidates.append(stream.url);
        } else if (!playlist::isStreamUrl(stream.url)) {
            qCWarning(lcPlayer) << "not a stream address, not opened:" << stream.url.scheme();
        }
    }
    m_streamIndex = 0;
    m_attempt = 0;
    m_stationReported = false;
    m_failures.clear();
    m_failure = Failure::None;
    m_byContent.clear();
    m_hlsUrls.clear();
    m_filler->reset();
    m_titleOrder.reset();
    m_streamName.clear();
    m_statedBitrate = 0;
    m_measuredBitrate = 0;
    setSong({});
    if (m_facts != StreamFacts{}) {
        m_facts = {};
        Q_EMIT factsChanged(m_facts);
    }
    // The new station's level and offset: at once when nothing sounds, else once the old one
    // has faded out. Set at once, they raised the old station's last moment (its levelling gone)
    // as a sudden bump before the new one began (owner, 2026-12-21).
    const auto levelForNew = [this, lufs = station.loudnessLufs, offset = station.volumeOffsetDb] {
        m_sound->startStation(lufs);
        m_sound->setStationOffsetDb(offset);
    };
    const bool fadesOut = wasSounding && m_fadeBetween && !m_candidates.isEmpty();
    if (!fadesOut) {
        levelForNew();
    }
    m_playClock.start();
    Q_EMIT stationChanged(m_station);
    Q_EMIT streamIndexChanged(m_streamIndex);
    setState(State::Connecting);

    // A slow start asked for a station that never sounded ends with it.
    const bool rampLeft = std::exchange(m_rampMs, rampMs) > 0;
    if (m_candidates.isEmpty()) {
        m_mpv->command({u"stop"_s});
        m_failure = Failure::NotSound;
        const bool rampAsked = std::exchange(m_rampMs, 0) > 0;
        if (rampLeft || rampAsked || std::exchange(m_fadeInPending, false)) {
            m_sound->setFade(1.0);
        }
        setState(State::NotAnswering);
        Q_EMIT stationNotAnswering(m_station.id);
        return;
    }
    if (fadesOut) {
        // The old station fades out first; the new one starts as the fade ends.
        m_fadeInPending = true;
        m_sound->rampFade(0.0, kStationFadeMs);
        m_fadeWait = new QObject(this);
        connect(m_sound, &SoundChain::fadeFinished, m_fadeWait, [this, levelForNew] {
            m_fadeWait->deleteLater();
            if (m_state == State::Connecting) {
                levelForNew();
                startCandidate();
            }
        });
        return;
    }
    if (rampMs > 0) {
        m_sound->setFade(0.0);
    } else if (rampLeft && !m_fadeInPending) {
        m_sound->setFade(1.0);
    }
    startCandidate();
}

void Player::retry()
{
    if (m_station.isValid()) {
        play(m_station);
    }
}

void Player::stop()
{
    if (m_state == State::Idle || m_state == State::Stopped) {
        return;
    }
    halt();
    reportLoudness();
    m_mpv->command({u"stop"_s});
    const bool rampLeft = std::exchange(m_rampMs, 0) > 0;
    if (std::exchange(m_fadeInPending, false) || rampLeft) {
        m_sound->setFade(1.0);
    }
    setSong({});
    setState(State::Stopped);
}

void Player::halt()
{
    delete m_fadeWait;
    m_retryTimer.stop();
    m_connectTimer.stop();
    m_stallTimer.stop();
    m_stalled = false;
    m_halted = true;
    m_resolver->cancel();
    m_hls->cancel();
    ++m_loads;
    m_mpvQueued = 0;
}

void Player::reconnect()
{
    if (m_state == State::Playing || m_state == State::Reconnecting) {
        halt();
        setState(State::Reconnecting);
        startCandidate();
    }
}

void Player::selectStream(int index)
{
    if (index < 0 || index >= m_candidates.size()) {
        return;
    }
    halt();
    m_streamIndex = index;
    m_attempt = 0;
    m_failure = Failure::None;
    Q_EMIT streamIndexChanged(index);
    setState(State::Connecting);
    startCandidate();
}

void Player::addStream(const QUrl& url)
{
    if (!playlist::isStreamUrl(url) || m_candidates.contains(url) || m_state == State::Idle ||
        m_state == State::Stopped) {
        return;
    }
    const qsizetype at = std::min<qsizetype>(m_streamIndex + 1, m_candidates.size());
    m_candidates.insert(at, url);
    qCDebug(lcPlayer) << "another address for" << m_station.name << url;
    if (m_state == State::NotAnswering) {
        selectStream(int(at));
    }
}

void Player::startCandidate()
{
    if (m_streamIndex >= m_candidates.size()) {
        return;
    }
    const QUrl url = m_candidates.at(m_streamIndex);
    m_streamPlayed = false;
    m_connectTimer.start(m_retry.connectTimeoutMs);
    if (StreamResolver::needsResolving(url)) {
        m_resolver->resolve(url);
        return;
    }
    load(url);
    // mpv reads every variant of an HLS master before it plays (two pieces of each); the one
    // to play is picked here meanwhile, and the player moves to it if it is still waiting.
    if (playlist::kindFromUrl(url) == playlist::Kind::Hls && !m_streamPlayed) {
        m_hls->inspectHls(url, m_preferLight);
    }
}

void Player::onHlsVariant(const QUrl& master, const QUrl& variant)
{
    if ((m_state != State::Connecting && m_state != State::Reconnecting) || m_streamPlayed ||
        currentUrl() != master || m_candidates.contains(variant) || m_hlsUrls.contains(variant)) {
        return;
    }
    // Known as HLS from here on, and never chosen twice.
    m_hlsUrls.append(variant);
    qCInfo(lcPlayer) << "HLS master, playing its variant" << variant;
    m_candidates.insert(m_streamIndex, variant);
    load(variant);
}

void Player::onEnded(const MpvHandle::EndFile& end)
{
    if (end.reason == MPV_END_FILE_REASON_REDIRECT) {
        // mpv opened a playlist itself and plays its entries next.
        if (end.insertedEntries <= 0) {
            attemptFailed(u"the playlist lists no stream"_s, Failure::NotSound);
            return;
        }
        m_mpvQueued = std::max(0, end.insertedEntries - 1);
        return;
    }
    if (end.reason != MPV_END_FILE_REASON_EOF && end.reason != MPV_END_FILE_REASON_ERROR) {
        return;
    }
    if (m_mpvQueued > 0) {
        --m_mpvQueued;
        return;
    }
    const QUrl url = currentUrl();
    if (end.reason == MPV_END_FILE_REASON_ERROR && end.error == MPV_ERROR_UNKNOWN_FORMAT && !m_streamPlayed &&
        url.isValid() && !m_byContent.contains(url) &&
        (m_state == State::Connecting || m_state == State::Reconnecting)) {
        // Not a stream mpv knows: perhaps a playlist with no name that says so.
        m_byContent.append(url);
        m_resolver->resolve(url, true);
        return;
    }
    if (end.reason == MPV_END_FILE_REASON_EOF) {
        attemptFailed(u"the stream ended"_s);
        return;
    }
    // libmpv hands over its log after its events: what the server said comes a moment later.
    QMetaObject::invokeMethod(
        this,
        [this, error = end.error, load = m_loads] {
            if (load != m_loads) {
                return;
            }
            attemptFailed(m_mpv->errorString(error),
                          error == MPV_ERROR_UNKNOWN_FORMAT ? Failure::NotSound : m_attemptFailure);
        },
        Qt::QueuedConnection);
}

void Player::onLog(const QString& prefix, const QString& text)
{
    if (!prefix.startsWith(u"ffmpeg"_s)) {
        return;
    }
    // An HLS playlist read once that names its pieces against an address it was moved from:
    // they are not found. Read again as FFmpeg does on its own, at once.
    if (m_hlsOneFetch && !m_streamPlayed && text.startsWith(u"hls: Failed to open segment"_s)) {
        m_hlsOneFetch = false;
        const QUrl url = currentUrl();
        m_hlsTwoFetches.insert(url);
        qCInfo(lcPlayer) << "HLS pieces not found from the playlist read once; reading it again" << url;
        QMetaObject::invokeMethod(
            this,
            [this, url, load = m_loads] {
                if (load == m_loads && currentUrl() == url) {
                    this->load(url);
                }
            },
            Qt::QueuedConnection);
        return;
    }
    static const QRegularExpression kHttp(u"HTTP error (\\d{3})"_s);
    const QRegularExpressionMatch http = kHttp.match(text);
    if (!http.hasMatch()) {
        return;
    }
    const int status = http.captured(1).toInt();
    if (status == 401 || status == 403 || status == 451) {
        m_attemptFailure = Failure::Refused;
    } else if (status == 404 || status == 410) {
        m_attemptFailure = Failure::Gone;
    }
}

void Player::load(const QUrl& url)
{
    if (!playlist::isStreamUrl(url)) {
        // Every address reaches mpv through here: an HLS variant or a playlist's entry too.
        qCWarning(lcPlayer) << "not a stream address, not opened:" << url.scheme();
        QMetaObject::invokeMethod(
            this,
            [this, load = m_loads] {
                if (load == m_loads) {
                    attemptFailed(u"not a stream address"_s, Failure::NotSound);
                }
            },
            Qt::QueuedConnection);
        return;
    }
    qCDebug(lcPlayer) << "loading" << url;
    m_mpvQueued = 0;
    m_attemptFailure = Failure::NoAnswer;
    ++m_loads;
    // The filters are set for this stream now, never while it plays; another stream may have
    // another sample rate, and the equalizer's top bands wait for it.
    m_sound->prepareStream();
    // The visualizer's graph changes only here, as a stream loads, never while one plays:
    // mpv rebuilds the sound path when it changes, and clearing it leaves no sound (ADR-008).
    const QString graph = m_graphWanted && m_visualizer != nullptr && m_visualizer->prepare() ? Visualizer::graph()
                                                                                              : QString();
    if (graph != m_graph) {
        m_graph = graph;
        m_mpv->setProperty("lavfi-complex", m_graph);
    }
    // HLS reads its pieces through mpv's references, which are off for every other stream. mpv
    // reads an HLS playlist to see what it is and then, by its own rule for HLS, lets FFmpeg
    // fetch it again on a new connection; without that rule FFmpeg reads the copy mpv has: a
    // playlist fetch and a connection fewer before the first sound. A playlist that was moved
    // elsewhere and names its pieces from there needs FFmpeg's own fetch (onLog()).
    const bool hls = playlist::kindFromUrl(url) == playlist::Kind::Hls || m_hlsUrls.contains(url);
    m_hlsOneFetch = hls && !m_hlsTwoFetches.contains(url);
    QVariantList command{u"loadfile"_s, url.toString(QUrl::FullyEncoded), u"replace"_s};
    if (hls) {
        command << u"-1"_s
                << (m_hlsOneFetch ? u"access-references=yes,demuxer-lavf-hacks=no"_s : u"access-references=yes"_s);
    }
    m_mpv->command(command);
}

void Player::onPlaybackRestarted()
{
    // After a halt, what mpv still says of the stream given up on counts for nothing.
    if ((m_state != State::Connecting && m_state != State::Reconnecting) || m_halted) {
        return;
    }
    m_connectTimer.stop();
    m_attempt = 0;
    m_streamPlayed = true;
    const bool first = !m_stationReported;
    if (first) {
        m_stationReported = true;
        Q_EMIT firstSound(m_playClock.elapsed());
        Q_EMIT streamChecked(m_station.id, currentUrl(), true);
        qCInfo(lcPlayer) << "playing" << m_station.name << "after" << m_playClock.elapsed() << "ms from"
                         << currentUrl();
    }
    // The alarm's slow start takes the place of the short fade-in after a change of station.
    if (const int rampMs = std::exchange(m_rampMs, 0); rampMs > 0) {
        m_fadeInPending = false;
        m_sound->rampFade(1.0, rampMs);
    } else if (std::exchange(m_fadeInPending, false)) {
        m_sound->rampFade(1.0, kStationFadeInMs);
    }
    setState(State::Playing);
    if (m_coreIdle) {
        // Started but not moving yet: if it never moves, that is a stall.
        m_stallTimer.start(m_retry.stallMs);
    }
}

void Player::attemptFailed(const QString& reason, Failure failure)
{
    if (m_state == State::Idle || m_state == State::Stopped || m_state == State::NotAnswering) {
        return;
    }
    halt();
    const QUrl url = currentUrl();
    qCInfo(lcPlayer) << "stream failed:" << url << reason << failure;
    // A stream that played gets every pause; one that never answered gets the first only, and
    // none when it timed out or the server said it is not there for us.
    const bool final = failure != Failure::NoAnswer || reason == u"no sound in time"_s;
    const int allowed = m_streamPlayed || m_stationReported ? int(m_retry.delaysMs.size())
                        : final                             ? 0
                                                            : std::min<int>(1, int(m_retry.delaysMs.size()));
    setState(m_stationReported ? State::Reconnecting : State::Connecting);
    if (m_attempt < allowed) {
        m_retryTimer.start(m_retry.delaysMs.at(m_attempt));
        ++m_attempt;
        return;
    }
    m_failures.append(failure);
    Q_EMIT streamChecked(m_station.id, url, false);
    if (m_streamIndex + 1 < m_candidates.size()) {
        ++m_streamIndex;
        m_attempt = 0;
        Q_EMIT streamIndexChanged(m_streamIndex);
        startCandidate();
        return;
    }
    m_mpv->command({u"stop"_s});
    if (std::exchange(m_rampMs, 0) > 0) {
        m_sound->setFade(1.0);
    }
    setSong({});
    m_failure = std::ranges::all_of(m_failures, [this](Failure f) { return f == m_failures.constFirst(); })
                    ? m_failures.constFirst()
                    : Failure::NoAnswer;
    setState(State::NotAnswering);
    Q_EMIT stationNotAnswering(m_station.id);
}

void Player::onProperty(const QString& name, const QVariant& value)
{
    if (name == u"metadata") {
        onMetadata(value.toMap());
    } else if (name == u"current-tracks/audio") {
        onTrack(value.toMap());
        if (m_state == State::Playing && value.toMap().isEmpty()) {
            // The sound's track went away under a playing stream: never left showing Playing.
            attemptFailed(u"the sound stopped"_s);
        }
    } else if (name == u"idle-active") {
        if (m_state == State::Playing && value.toBool()) {
            attemptFailed(u"the player stopped"_s);
        }
    } else if (name == u"core-idle") {
        // mpv is not moving: buffering, or stuck. Playing that long without moving is a stall,
        // the same as waiting for the cache.
        m_coreIdle = value.toBool();
        if (m_coreIdle && m_state == State::Playing) {
            m_stallTimer.start(m_retry.stallMs);
        } else if (!m_coreIdle) {
            m_stallTimer.stop();
            // Moving again after a stall; not the last of a stream already given up on.
            if (m_state == State::Reconnecting && m_streamPlayed && m_stalled && !m_halted) {
                m_stalled = false;
                m_connectTimer.stop();
                setState(State::Playing);
            }
        }
    } else if (name == u"audio-params") {
        const QVariantMap params = value.toMap();
        StreamFacts facts = m_facts;
        facts.sampleRateHz = params.value(u"samplerate"_s).toInt();
        facts.channels = params.value(u"channel-count"_s).toInt();
        if (facts.sampleRateHz > 0) {
            m_sound->setSampleRate(facts.sampleRateHz);
        }
        if (facts != m_facts) {
            m_facts = facts;
            Q_EMIT factsChanged(m_facts);
        }
    } else if (name == u"audio-bitrate") {
        m_measuredBitrate = usualBitrate(value.toDouble() / 1000.0);
        const int bitrate = m_statedBitrate > 0 ? m_statedBitrate : m_measuredBitrate;
        if (bitrate != m_facts.bitrateKbps && bitrate > 0) {
            m_facts.bitrateKbps = bitrate;
            Q_EMIT factsChanged(m_facts);
        }
    } else if (name == u"paused-for-cache") {
        if (value.toBool() && m_state == State::Playing) {
            m_stallTimer.start(m_retry.stallMs);
        } else if (!value.toBool() && !m_coreIdle) {
            m_stallTimer.stop();
            if (m_state == State::Reconnecting && m_streamPlayed && m_stalled && !m_halted) {
                m_stalled = false;
                m_connectTimer.stop();
                setState(State::Playing);
            }
        }
    } else if (name == u"audio-device-list") {
        m_devices.clear();
        for (const QVariant& entry : value.toList()) {
            const QVariantMap device = entry.toMap();
            m_devices.append(AudioDevice{.name = device.value(u"name"_s).toString(),
                                         .description = device.value(u"description"_s).toString()});
        }
        Q_EMIT audioDevicesChanged();
    }
}

void Player::onMetadata(const QVariantMap& metadata)
{
    const QString name = songtitle::decode(metadata.value(u"icy-name"_s).toByteArray()).trimmed();
    if (name != m_streamName) {
        m_streamName = name;
        Q_EMIT streamNameChanged(name);
    }
    m_statedBitrate = metadata.value(u"icy-br"_s).toByteArray().split(',').value(0).trimmed().toInt();
    SongInfo song = songtitle::fromMetadata(metadata, m_station.name.isEmpty() ? m_streamName : m_station.name);
    if (!song.raw.isEmpty() && m_filler->isFiller(song.raw)) {
        song.artist.clear();
        song.title.clear();
    }
    setSong(m_titleOrder.isTitleFirst() ? songtitle::titleFirst(song) : song);
}

void Player::noteSongMatch(const SongInfo& song, TitleOrder::Match match)
{
    if (m_titleOrder.isTitleFirst() || song.artist != m_song.artist || song.title != m_song.title) {
        return;
    }
    m_titleOrder.heard(match);
    if (m_titleOrder.isTitleFirst()) {
        qCInfo(lcPlayer) << "the station sends the title first";
        setSong(songtitle::titleFirst(m_song));
    }
}

void Player::onTrack(const QVariantMap& track)
{
    StreamFacts facts = m_facts;
    facts.codec = codecName(track.value(u"codec"_s).toString(), track.value(u"codec-profile"_s).toString());
    if (facts != m_facts) {
        m_facts = facts;
        Q_EMIT factsChanged(m_facts);
    }
}

void Player::setSong(const SongInfo& song)
{
    if (song == m_song) {
        m_song.raw = song.raw;
        return;
    }
    m_song = song;
    if (!song.isEmpty()) {
        qCInfo(lcPlayer).noquote() << "song:" << song.display();
    }
    Q_EMIT songChanged(m_song);
}

void Player::reportLoudness()
{
    if (m_sound != nullptr && m_station.isValid() && std::isfinite(m_sound->measuredLufs())) {
        Q_EMIT loudnessMeasured(m_station.id, m_sound->measuredLufs());
    }
}

int Player::volume() const
{
    return m_sound != nullptr ? m_sound->volume() : 80;
}

void Player::setVolume(int volume)
{
    ensureStarted();
    if (m_sound == nullptr || std::clamp(volume, 0, 100) == m_sound->volume()) {
        return;
    }
    m_sound->setVolume(volume);
    Q_EMIT volumeChanged(m_sound->volume());
}

bool Player::isMuted() const
{
    return m_sound != nullptr && m_sound->isMuted();
}

void Player::setMuted(bool muted)
{
    ensureStarted();
    if (m_sound == nullptr || muted == m_sound->isMuted()) {
        return;
    }
    m_sound->setMuted(muted);
    Q_EMIT mutedChanged(muted);
}

bool Player::isLoudnessLevelling() const
{
    return m_sound == nullptr || m_sound->isLevelling();
}

void Player::setLoudnessLevelling(bool on)
{
    ensureStarted();
    if (m_sound == nullptr || on == m_sound->isLevelling()) {
        return;
    }
    m_sound->setLevelling(on);
    Q_EMIT loudnessLevellingChanged(on);
}

void Player::setStationVolumeOffset(double db)
{
    m_station.volumeOffsetDb = db;
    if (m_sound != nullptr) {
        m_sound->setStationOffsetDb(db);
    }
}

void Player::setAudioDevice(const QString& name)
{
    ensureStarted();
    const QString device = name.isEmpty() ? u"auto"_s : name;
    if (device == m_device) {
        return;
    }
    m_device = device;
    m_mpv->setProperty("audio-device", device);
    Q_EMIT audioDeviceChanged(device);
}

double Player::fade() const
{
    return m_sound != nullptr ? m_sound->fade() : 1.0;
}

void Player::setFade(double factor)
{
    ensureStarted();
    if (m_sound != nullptr) {
        m_sound->setFade(factor);
    }
}

void Player::fadeTo(double factor, int milliseconds)
{
    ensureStarted();
    if (m_sound != nullptr) {
        m_sound->rampFade(factor, milliseconds);
    }
}

} // namespace radiobox::services
