#include "app/adapters/player_adapter.h"

#include "app/adapters/convert.h"
#include "app/adapters/library_adapter.h"
#include "core/settings/settings.h"
#include "services/catalogue/catalogue.h"
#include "services/library/history.h"
#include "services/library/library.h"
#include "services/player/equalizer.h"
#include "services/player/mpv_library.h"
#include "services/player/player.h"
#include "services/player/recorder.h"
#include "services/player/song_artwork.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <utility>

using namespace Qt::StringLiterals;

namespace radiobox::app {

using Phase = ui::model::PlayingState::Phase;
using SvcPlayer = services::Player;

namespace {

constexpr double kQuietestFactor = 0.05;
constexpr double kDecibelsPerDecade = 20.0;
constexpr double kPercent = 100.0;

Phase phaseOf(SvcPlayer::State state)
{
    switch (state) {
    case SvcPlayer::State::Idle:
        return Phase::Nothing;
    case SvcPlayer::State::Stopped:
        return Phase::Stopped;
    case SvcPlayer::State::Connecting:
        return Phase::Connecting;
    case SvcPlayer::State::Playing:
        return Phase::Playing;
    case SvcPlayer::State::Reconnecting:
        return Phase::Reconnecting;
    case SvcPlayer::State::NotAnswering:
        break;
    }
    return Phase::NotAnswering;
}

} // namespace

QString recordingFolder(const core::Settings& settings)
{
    const QString chosen = settings.recordingFolder();
    if (!chosen.isEmpty()) {
        return chosen;
    }
    return QDir(QStandardPaths::writableLocation(QStandardPaths::MusicLocation)).filePath(u"Radiobox"_s);
}

PlayerAdapter::PlayerAdapter(SvcPlayer& player, services::Recorder& recorder, services::catalogue::Catalogue& catalogue,
                             LibraryAdapter& library, core::Settings& settings, QObject* parent)
    : ui::model::Player(parent)
    , m_player(player)
    , m_recorder(recorder)
    , m_catalogue(catalogue)
    , m_library(library)
    , m_settings(settings)
{
    m_state.volume = m_settings.volume();
    m_state.muted = m_settings.muted();
    m_player.setVolume(m_state.volume);
    m_player.setMuted(m_state.muted);
    m_state.equalizerOn = m_player.equalizer() != nullptr && m_player.equalizer()->isEnabled();

    connect(&m_player, &SvcPlayer::stateChanged, this, &PlayerAdapter::onPlayerState);
    connect(&m_player, &SvcPlayer::songChanged, this, &PlayerAdapter::onSong);
    connect(&m_player, &SvcPlayer::volumeChanged, this, [this](int volume) {
        m_state.volume = volume;
        publish();
    });
    connect(&m_player, &SvcPlayer::mutedChanged, this, [this](bool muted) {
        m_state.muted = muted;
        publish();
    });
    connect(&m_player, &SvcPlayer::streamChecked, this, [this](const QString& id, const QUrl& /*url*/, bool works) {
        if (convert::libraryIdOf(id) == 0 && works) {
            m_catalogue.recordPlaySuccess(id);
        }
    });
    connect(&m_player, &SvcPlayer::stationNotAnswering, this, [this](const QString& id) {
        if (convert::libraryIdOf(id) == 0) {
            m_catalogue.recordPlayFailure(id);
        }
    });
    connect(&m_catalogue, &services::catalogue::Catalogue::playAddress, this,
            [this](const QString& uuid, const QUrl& stream, bool fresh) {
                if (uuid != m_resolving) {
                    return;
                }
                m_resolving.clear();
                // The saved address is playing already; a newer one is kept to fall back on.
                if (fresh && m_player.station().id == uuid) {
                    m_player.addStream(stream);
                }
            });
    connect(&m_recorder, &services::Recorder::stateChanged, this, &PlayerAdapter::onRecorder);
    // Another station stops the recording (owner, 2026-12-19): a recording that went on out of
    // sight, with no Stop where the listener looks, read as one that could not be stopped. Every
    // way to another station (a click, next favourite, the alarm, the tray, media keys) goes
    // through Player::play; another quality of the same station, a reconnect and the same station
    // again do not, so they keep recording.
    connect(&m_player, &services::Player::stationChanged, this, &PlayerAdapter::stopRecordingOfAnother);
    // Stop stops the recording too (owner, 2026-12-19), from wherever it comes: the bar, the tray,
    // media keys, the sleep timer.
    connect(&m_player, &services::Player::stateChanged, this, [this](services::Player::State state) {
        if (state == services::Player::State::Stopped) {
            if (std::exchange(m_recordAfterSaving, false)) {
                onRecorder();
            }
            m_recorder.stop();
        }
    });
    connect(&m_recorder, &services::Recorder::recordingFinished, this,
            [this](const services::RecordingInfo& info) {
                ++m_recordingSaved;
                m_recordingWholeSeconds = info.whole ? static_cast<int>(info.seconds) : 0;
            });
    connect(&m_recorder, &services::Recorder::stopped, this, [this] {
        // Once the files are written, say what was kept; Recording 00:40 in the bar and then no
        // file at all says why, and how to keep one.
        const QString name = m_recordingName;
        const bool asked = std::exchange(m_recordingAsked, false);
        m_state.savingRecording.clear();
        m_state.savingSong = {};
        publish();
        if (asked) {
            if (m_recordingSaved > 0) {
                Q_EMIT recordingSaved(name, m_recordingSaved,
                                      m_recordingSaved == 1 ? m_recordingWholeSeconds : 0);
            } else if (m_recordingSkipsPart) {
                Q_EMIT recordingKeptNothing(name);
            }
        }
        // Record pressed while it was being saved: now it starts, if the station still plays.
        if (std::exchange(m_recordAfterSaving, false)) {
            onRecorder();
            setRecording(true);
        }
    });
    connect(&m_recorder, &services::Recorder::failed, this, [this](const QString& reason) {
        // Said here; the stop that follows has nothing more to say.
        m_recordingAsked = false;
        // A folder that cannot be written is told before the start.
        if (!m_player.isAvailable()) {
            Q_EMIT problem(playerProblem());
        } else if (reason.contains(u"stopped answering"_s)) {
            Q_EMIT problem(tr("The recording of %1 stopped: the station stopped answering. What was recorded is in "
                              "Recordings.")
                               .arg(m_recorder.station().name));
        } else {
            Q_EMIT problem(tr("Cannot record: the station sends no sound to record."));
        }
    });
    connect(&m_recorder, &services::Recorder::elapsedChanged, this, &PlayerAdapter::onRecorder);
    connect(&m_recorder, &services::Recorder::songChanged, this, &PlayerAdapter::onRecorder);
}

PlayerAdapter::~PlayerAdapter()
{
    endHistory();
}

void PlayerAdapter::showTools(int sleepSecondsLeft, bool equalizerOn, bool sleepFading)
{
    if (m_state.sleepSecondsLeft == sleepSecondsLeft && m_state.equalizerOn == equalizerOn &&
        m_state.sleepFading == sleepFading) {
        return;
    }
    m_state.sleepSecondsLeft = sleepSecondsLeft;
    m_state.equalizerOn = equalizerOn;
    m_state.sleepFading = sleepFading;
    publish();
}

void PlayerAdapter::noteStoppedBySleep()
{
    m_state.stoppedBySleep = true;
    publish();
}

void PlayerAdapter::publish()
{
    Q_EMIT stateChanged();
}

void PlayerAdapter::restoreLast(bool play)
{
    const ui::model::Stations last = m_library.recentlyPlayed(1);
    if (last.isEmpty() || m_state.phase != Phase::Nothing) {
        return;
    }
    m_state.station = last.constFirst();
    m_state.phase = Phase::Stopped;
    publish();
    if (play) {
        this->play(m_state.station);
    }
}

PlayerAdapter::WakeStep PlayerAdapter::wakeStep(services::Player::State state, bool networkReturned)
{
    switch (state) {
    case SvcPlayer::State::Playing:
    case SvcPlayer::State::Reconnecting:
        return WakeStep::Reconnect;
    case SvcPlayer::State::NotAnswering:
        return networkReturned ? WakeStep::Retry : WakeStep::Nothing;
    case SvcPlayer::State::Idle:
    case SvcPlayer::State::Stopped:
    case SvcPlayer::State::Connecting:
        break;
    }
    return WakeStep::Nothing;
}

void PlayerAdapter::wake(bool networkReturned)
{
    switch (wakeStep(m_player.state(), networkReturned)) {
    case WakeStep::Reconnect:
        m_player.reconnect();
        break;
    case WakeStep::Retry:
        retry();
        break;
    case WakeStep::Nothing:
        break;
    }
}

void PlayerAdapter::setArtwork(services::SongArtwork* artwork)
{
    if (m_artwork != nullptr) {
        disconnect(m_artwork, nullptr, this, nullptr);
    }
    m_artwork = artwork;
    if (artwork == nullptr) {
        return;
    }
    connect(artwork, &services::SongArtwork::found, this, [this](const services::SongArtwork::Art& art) {
        // A station that sends the title first is learnt from the songs the catalogue knows.
        if (art.match != services::TitleOrder::Match::None) {
            m_player.noteSongMatch(art.song, art.match);
        }
        if (art.isNull() || !art.url.isLocalFile() ||
            services::SongArtwork::keyOf(art.song) != services::SongArtwork::keyOf(m_song)) {
            return;
        }
        m_state.song.coverFile = art.url.toLocalFile();
        m_state.song.coverFrom = art.source;
        publish();
    });
}

services::Station PlayerAdapter::playable(const ui::model::Station& station, const QUrl& first) const
{
    services::Station out;
    out.id = station.id;
    out.name = station.name;
    const auto add = [&out](const QUrl& url, const QString& codec, int bitrate) {
        if (url.isValid() && !url.isEmpty() &&
            std::none_of(out.streams.cbegin(), out.streams.cend(),
                         [&url](const services::StationStream& s) { return s.url == url; })) {
            out.streams.append(services::StationStream{.url = url, .codec = codec, .bitrateKbps = bitrate});
        }
    };
    add(first, station.codec, station.bitrate);
    if (convert::libraryIdOf(station.id) == 0 && m_catalogue.isReady()) {
        // The address as the station gave it (a playlist or one that redirects) may lead to a
        // newer stream than the one saved from it.
        if (const auto saved = m_catalogue.reader().station(station.id)) {
            add(QUrl(saved->playUrl()), saved->codec, saved->bitrate);
            add(QUrl(saved->url), saved->codec, saved->bitrate);
        }
        for (const services::catalogue::Station& alt : m_catalogue.reader().alternatives(station.id)) {
            add(QUrl(alt.playUrl()), alt.codec, alt.bitrate);
        }
    }
    if (const auto known = m_library.serviceStation(station.id)) {
        add(QUrl(known->playUrl()), known->codec, known->bitrate);
    }
    if (const qint64 id = m_library.libraryId(station.id); id != 0) {
        if (const auto kept = m_library.library().station(id); kept && kept->loudness != 0) {
            const double factor = std::max(kQuietestFactor, 1.0 + (kept->loudness / kPercent));
            out.volumeOffsetDb = kDecibelsPerDecade * std::log10(factor);
        }
    }
    return out;
}

QString PlayerAdapter::playerProblem() const
{
    if (services::MpvLibrary::instance() == nullptr) {
        const QString why = services::MpvLibrary::lastError();
        if (why.contains(u" lacks "_s) || why.contains(u"client API"_s)) {
            return tr("Radiobox cannot play: the player library libmpv on this computer is too old or not the "
                      "right one. Update mpv, then start Radiobox again.");
        }
        return tr("Radiobox cannot play: the player library libmpv was not found. Install mpv from your system's "
                  "software source, then start Radiobox again.");
    }
    return tr("Radiobox cannot play: the player did not start (%1). Start Radiobox again; if it keeps "
              "happening, tell us with Report a problem in the main menu.")
        .arg(m_player.errorText());
}

void PlayerAdapter::play(const ui::model::Station& station)
{
    if (!station.isValid()) {
        return;
    }
    if (!m_player.isAvailable()) {
        // Nothing would ever answer: the bar must not wait, and no station is marked as failing.
        m_state.station = station;
        m_state.phase = Phase::Stopped;
        publish();
        Q_EMIT problem(playerProblem());
        return;
    }
    endHistory();
    m_state.station = station;
    m_state.song = {};
    m_song = {};
    m_state.phase = Phase::Connecting;
    publish();
    // The saved address plays at once. With plays counted, the directory is told in parallel,
    // and the address it answers with is kept in case the saved one fails.
    m_resolving.clear();
    start({});
    if (convert::libraryIdOf(station.id) == 0 && m_catalogue.isReady() && m_catalogue.reportsPlays() &&
        m_player.station().id == station.id) {
        m_resolving = station.id;
        m_catalogue.resolveForPlay(station.id);
    }
}

void PlayerAdapter::playRampingUp(const ui::model::Station& station, int rampMs)
{
    m_rampMs = rampMs;
    play(station);
    m_rampMs = 0;
}

void PlayerAdapter::start(const QUrl& address)
{
    const services::Station station = playable(m_state.station, address);
    if (!station.isValid()) {
        m_state.phase = Phase::NotAnswering;
        publish();
        return;
    }
    if (m_rampMs > 0) {
        m_player.playRampingUp(station, m_rampMs);
    } else {
        m_player.play(station);
    }
}

void PlayerAdapter::stop()
{
    m_resolving.clear();
    m_player.stop();
    if (m_state.hasStation()) {
        m_state.phase = Phase::Stopped;
        m_state.song = {};
        m_song = {};
        publish();
    }
    endHistory();
}

void PlayerAdapter::playOrStop()
{
    if (m_state.isActive()) {
        stop();
    } else if (m_state.hasStation()) {
        play(m_state.station);
    }
}

void PlayerAdapter::retry()
{
    if (m_state.hasStation()) {
        play(m_state.station);
    }
}

void PlayerAdapter::step(int by)
{
    const ui::model::Stations favourites = m_library.favourites();
    if (favourites.isEmpty()) {
        return;
    }
    const auto at = std::find_if(favourites.cbegin(), favourites.cend(),
                                 [this](const ui::model::Station& s) { return s.id == m_state.station.id; });
    const auto size = favourites.size();
    const auto from = at == favourites.cend() ? (by > 0 ? size - 1 : 0) : at - favourites.cbegin();
    play(favourites.at(((from + by) % size + size) % size));
}

void PlayerAdapter::playPreviousFavourite()
{
    step(-1);
}

void PlayerAdapter::playNextFavourite()
{
    step(1);
}

void PlayerAdapter::setVolume(int volume)
{
    volume = std::clamp(volume, 0, 100);
    m_settings.setVolume(volume);
    m_player.setVolume(volume);
    if (m_state.muted) {
        setMuted(false);
    }
    m_state.volume = volume;
    publish();
}

void PlayerAdapter::setMuted(bool muted)
{
    m_settings.setMuted(muted);
    m_player.setMuted(muted);
    m_state.muted = muted;
    publish();
}

void PlayerAdapter::setRecording(bool recording)
{
    if (!recording) {
        if (std::exchange(m_recordAfterSaving, false)) {
            onRecorder();
        }
        m_recorder.stop();
        return;
    }
    // The last recording is still being written: this one starts once it is, and says it waits.
    if (m_state.phase == Phase::Playing && m_recorder.state() == services::Recorder::State::Stopping) {
        m_recordAfterSaving = true;
        onRecorder();
        return;
    }
    if (m_state.phase != Phase::Playing || m_recorder.isActive()) {
        return;
    }
    services::RecordingOptions options;
    options.folder = recordingFolder(m_settings);
    // A folder on a disk that was taken away, or that cannot be written: say so before anything starts.
    if (!QDir().mkpath(options.folder) || !QFileInfo(options.folder).isWritable()) {
        Q_EMIT problem(tr("Cannot record: the folder %1 cannot be written. Choose another in Settings, Recording.")
                           .arg(QDir::toNativeSeparators(options.folder)));
        return;
    }
    // A station that has not named a song since it began playing has no songs to cut at: it is
    // recorded as one file, or each song as its own file would keep nothing at all.
    options.perSong = m_settings.recordingPerSong() && !m_state.song.isEmpty();
    options.songPattern = m_settings.recordingNamePattern();
    options.skipIncompleteFirst = m_settings.recordingSkipIncomplete();
    if (!m_settings.recordingKeepMargin()) {
        options.marginSeconds = 0;
    }
    QDir().mkpath(options.folder);
    services::Station station = playable(m_state.station, m_player.currentUrl());
    m_recordingSaved = 0;
    m_recordingWholeSeconds = 0;
    m_recordingName = station.name;
    m_recordingSkipsPart = options.perSong && options.skipIncompleteFirst;
    m_recordingStation = m_player.station().id;
    m_recordingAsked = m_recorder.start(station, options);
}

void PlayerAdapter::stopRecordingOfAnother(const services::Station& playing)
{
    if (m_recordingStation != playing.id && std::exchange(m_recordAfterSaving, false)) {
        // A recording waiting to start was asked for the station that went.
        onRecorder();
    }
    if (m_recorder.isActive() && m_recordingStation != playing.id) {
        m_recorder.stop();
    }
}

void PlayerAdapter::onRecorder()
{
    using RecState = services::Recorder::State;
    const RecState rec = m_recorder.state();
    const bool running = rec != RecState::Idle && rec != RecState::Stopping;
    m_state.recording = running || m_recordAfterSaving;
    m_state.recordingWaits = rec == RecState::Connecting || rec == RecState::Reconnecting || m_recordAfterSaving;
    m_state.recordedSeconds = running ? m_recorder.elapsedSeconds() : 0;
    // From Stop until stopped(): the last files are written (a song waits a little for its cover).
    if (rec == RecState::Stopping && m_recordingAsked) {
        m_state.savingRecording = m_recordingName;
        const services::SongInfo& song = m_recorder.song();
        m_state.savingSong = ui::model::Song{.artist = song.artist, .title = song.title, .coverFile = {}, .coverFrom = {}};
    }
    publish();
}

void PlayerAdapter::onPlayerState()
{
    const SvcPlayer::State state = m_player.state();
    const Phase phase = phaseOf(state);
    switch (m_player.failure()) {
    case SvcPlayer::Failure::Refused:
        m_state.why = ui::model::PlayingState::Why::Refused;
        break;
    case SvcPlayer::Failure::Gone:
        m_state.why = ui::model::PlayingState::Why::Gone;
        break;
    case SvcPlayer::Failure::NotSound:
        m_state.why = ui::model::PlayingState::Why::NoSound;
        break;
    case SvcPlayer::Failure::None:
    case SvcPlayer::Failure::NoAnswer:
        m_state.why = ui::model::PlayingState::Why::NoAnswer;
        break;
    }
    if (phase == Phase::Nothing && m_state.hasStation()) {
        m_state.phase = Phase::Stopped;
    } else {
        m_state.phase = phase;
    }
    if (phase != Phase::Stopped && phase != Phase::Nothing) {
        m_state.stoppedBySleep = false;
    }
    if (phase == Phase::Playing) {
        beginHistory();
    } else if (phase == Phase::Stopped || phase == Phase::NotAnswering) {
        m_state.song = {};
        m_song = {};
        endHistory();
    }
    onRecorder();
}

void PlayerAdapter::onSong(const services::SongInfo& song)
{
    m_song = song;
    m_state.song = ui::model::Song{.artist = song.artist, .title = song.title, .coverFile = {}, .coverFrom = {}};
    // Covers are asked for only while the listener allows it; a title alone finds the wrong song.
    if (m_artwork != nullptr && m_settings.songCovers() && !song.artist.isEmpty()) {
        const services::SongArtwork::Art* known = m_artwork->known(song);
        if (known == nullptr) {
            m_artwork->lookUp(song);
        } else if (!known->isNull() && known->url.isLocalFile()) {
            m_state.song.coverFile = known->url.toLocalFile();
            m_state.song.coverFrom = known->source;
        }
    }
    if (!song.isEmpty() && m_historyStation != 0) {
        m_library.library().history().addSong(m_historyStation, m_state.station.name, song.artist, song.title);
    }
    publish();
}

void PlayerAdapter::beginHistory()
{
    if (m_historyEntry != 0) {
        return;
    }
    m_historyStation = m_library.remember(m_state.station);
    if (m_historyStation != 0) {
        m_historyEntry = m_library.library().history().startedPlaying(m_historyStation);
    }
}

void PlayerAdapter::endHistory()
{
    if (m_historyEntry != 0 && m_library.library().isOpen()) {
        m_library.library().history().stoppedPlaying(m_historyEntry);
    }
    m_historyEntry = 0;
    m_historyStation = 0;
}

} // namespace radiobox::app
