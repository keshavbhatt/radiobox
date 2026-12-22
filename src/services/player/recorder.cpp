#include "services/player/recorder.h"

#include "services/player/mpv_handle.h"
#include "services/player/player_logging.h"
#include "services/player/song_artwork.h"
#include "services/player/song_title.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QPointer>
#include <QThreadPool>

#include <algorithm>
#include <memory>
#include <utility>

using namespace Qt::StringLiterals;

namespace radiobox::services {

namespace {

/// How long a finished song waits for its cover before it is tagged without one.
constexpr int kCoverWaitMs = 20000;
/// After Stop, the listener waits for "N songs saved": the last songs wait less for a cover.
constexpr int kStoppedCoverWaitMs = 5000;

/// dump-cache's start: a time, or the start of what is cached for a negative one. mpv takes
/// "no" there but then dumps nothing and ends the command at once; a start before the cache is
/// moved up to the cache's first packet.
QString startArg(double seconds)
{
    return seconds < 0 ? u"-1000000"_s : QString::number(seconds, 'f', 3);
}

} // namespace

Recorder::Recorder(QObject* parent)
    : QObject(parent)
    , m_filler(std::make_unique<RepeatedTitleFilter>())
    , m_userAgent(QCoreApplication::applicationName().toUtf8() + '/' +
                  QCoreApplication::applicationVersion().toUtf8())
{
    qRegisterMetaType<RecordingInfo>();
    qRegisterMetaType<RecordingOptions>();
    qRegisterMetaType<Recorder::State>();
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, [this] { Q_EMIT elapsedChanged(elapsedSeconds()); });
    m_retryTimer.setSingleShot(true);
    connect(&m_retryTimer, &QTimer::timeout, this, &Recorder::load);
}

Recorder::~Recorder()
{
    // Files still open are left as they are; stop() before quitting closes them properly.
    if (m_mpv && m_dump != 0) {
        qCWarning(lcRecorder) << "recorder destroyed while recording" << m_current.tempPath;
    }
}

void Recorder::setClientName(const QString& name, const QString& version)
{
    m_userAgent = name.toUtf8() + '/' + version.toUtf8();
}

bool Recorder::ensureHandle()
{
    if (m_mpv) {
        return m_mpv->isValid();
    }
    m_mpv = std::make_unique<MpvHandle>();
    const MpvHandle::Options options{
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
        {"ao", "null"},
        {"vo", "null"},
        {"vid", "no"},
        {"sid", "no"},
        {"audio-display", "no"},
        {"cache", "yes"},
        // The margin before a song is read back from here.
        {"demuxer-max-back-bytes", "8MiB"},
        {"demuxer-max-bytes", "16MiB"},
        {"network-timeout", "10"},
        {"stream-lavf-o", "reconnect=1,reconnect_streamed=1,reconnect_delay_max=2"},
        {"metadata-codepage", "utf-8"},
        {"user-agent", m_userAgent},
    };
    if (!m_mpv->create(options)) {
        qCWarning(lcRecorder) << "no recorder:" << m_mpv->errorText();
        return false;
    }
    connect(m_mpv.get(), &MpvHandle::playbackRestarted, this, &Recorder::onPlaybackRestarted);
    connect(m_mpv.get(), &MpvHandle::propertyRead, this, &Recorder::onCodec);
    connect(m_mpv.get(), &MpvHandle::commandFinished, this,
            [this](quint64 id, int error, const QVariant&) {
                if (error < 0) {
                    qCDebug(lcRecorder) << "command" << id << "ended:" << m_mpv->errorString(error);
                }
                onDumpFinished(id);
            });
    connect(m_mpv.get(), &MpvHandle::logMessage, this, [](const QString& level, const QString& prefix, const QString& text) {
        qCDebug(lcRecorder).noquote() << "mpv" << level << prefix << text;
    });
    m_mpv->requestLog("warn");
    connect(m_mpv.get(), &MpvHandle::fileEnded, this, [this](const MpvHandle::EndFile& end) {
        if (end.reason == MPV_END_FILE_REASON_EOF || end.reason == MPV_END_FILE_REASON_ERROR) {
            onDropped();
        }
    });
    connect(m_mpv.get(), &MpvHandle::propertyChanged, this, [this](const QString& name, const QVariant& value) {
        if (name == u"metadata") {
            onMetadata(value.toMap());
        } else if (name == u"playback-time") {
            m_playbackTime = value.toDouble();
        } else if (name == u"demuxer-cache-time") {
            onCacheTime(value.toDouble());
        } else if (name == u"current-tracks/audio") {
            m_extension = recordingfile::extensionFor(value.toMap().value(u"codec"_s).toString());
        }
    });
    m_mpv->observe("metadata", true);
    m_mpv->observe("playback-time");
    m_mpv->observe("demuxer-cache-time");
    m_mpv->observe("current-tracks/audio");
    return true;
}

bool Recorder::start(const Station& station, const RecordingOptions& options)
{
    if (isActive()) {
        QObject* const once = new QObject(this);
        connect(this, &Recorder::stopped, once, [this, once, station, options] {
            once->deleteLater();
            start(station, options);
        });
        stop();
        return true;
    }
    m_stopAsked = false;
    if (!station.isValid() || !ensureHandle()) {
        Q_EMIT failed(station.isValid() ? m_mpv->errorText() : u"the station has no stream"_s);
        return false;
    }
    if (!QDir().mkpath(options.folder)) {
        Q_EMIT failed(u"cannot make the folder "_s + options.folder);
        return false;
    }
    m_station = station;
    m_options = options;
    m_options.marginSeconds = std::clamp(options.marginSeconds, 0, 30);
    m_retry = 0;
    m_filler->reset();
    m_song = {};
    m_sawTitles = false;
    m_cutAt = -1.0;
    m_extension.clear();
    m_since.start();
    m_tick.start();
    setState(State::Connecting);
    load();
    return true;
}

void Recorder::load()
{
    m_playbackTime = 0.0;
    m_cacheTime = 0.0;
    const QUrl url = m_station.streams.constFirst().url;
    qCDebug(lcRecorder) << "connecting" << url;
    m_mpv->command({u"loadfile"_s, url.toString(QUrl::FullyEncoded), u"replace"_s});
}

int Recorder::elapsedSeconds() const
{
    return m_since.isValid() && isActive() ? int(m_since.elapsed() / 1000) : 0;
}

void Recorder::setState(State state)
{
    if (state != m_state) {
        m_state = state;
        Q_EMIT stateChanged(state);
    }
}

void Recorder::onPlaybackRestarted()
{
    if (m_state != State::Connecting && m_state != State::Reconnecting) {
        return;
    }
    m_retry = 0;
    // The file's name needs the codec, and the track's change may come only after this event:
    // ask for it, and begin when the answer comes.
    m_codecRead = m_mpv->readProperty("current-tracks/audio/codec");
}

void Recorder::onCodec(quint64 id, int error, const QVariant& codec)
{
    if (id == 0 || id != m_codecRead) {
        return;
    }
    m_codecRead = 0;
    if (m_state != State::Connecting && m_state != State::Reconnecting) {
        return;
    }
    if (error >= 0 && !codec.toString().isEmpty()) {
        m_extension = recordingfile::extensionFor(codec.toString());
    }
    if (m_extension.isEmpty()) {
        m_extension = u"mka"_s;
    }
    setState(State::Recording);
    qCInfo(lcRecorder) << "recording" << m_station.name << "as" << m_extension;
    if (!m_options.perSong) {
        beginSegment(-1.0, {}, true);
    } else if (!m_options.skipIncompleteFirst) {
        // Joined in the middle of a song: kept, and named as incomplete.
        beginSegment(-1.0, m_song, false);
    }
}

void Recorder::onMetadata(const QVariantMap& metadata)
{
    SongInfo song = songtitle::fromMetadata(metadata, m_station.name);
    if (!song.raw.isEmpty() && m_filler->isFiller(song.raw)) {
        song.artist.clear();
        song.title.clear();
    }
    if (song.raw == m_song.raw && song == m_song) {
        return;
    }
    // The first title on this connection names the song already playing when the recording
    // joined the stream, even when it comes after the recording began (on a slow machine it
    // can): it is not a new song starting.
    const bool firstTitle = !m_sawTitles && !song.isEmpty();
    m_sawTitles = m_sawTitles || !song.isEmpty();
    m_song = song;
    Q_EMIT songChanged(m_song);
    if (m_state != State::Recording || !m_options.perSong) {
        return;
    }
    if (firstTitle && m_cutAt < 0) {
        if (m_dump != 0 && m_current.song.isEmpty()) {
            // The part kept from the start of the stream is this song, incomplete.
            m_current.song = song;
        }
        return;
    }
    if (m_cutAt >= 0) {
        cutNow();
    }
    m_changedAt = m_playbackTime;
    m_nextSong = song;
    m_cutAt = m_changedAt + m_options.marginSeconds;
    onCacheTime(m_cacheTime);
}

void Recorder::onCacheTime(double cacheTime)
{
    m_cacheTime = cacheTime;
    // The new file starts once the cache holds the margin after the change, so the old one
    // gets it too.
    if (m_cutAt >= 0 && m_cacheTime >= m_cutAt && m_state == State::Recording) {
        cutNow();
    }
}

void Recorder::cutNow()
{
    const double start = std::max(0.0, m_changedAt - m_options.marginSeconds);
    m_current.end = m_cutAt;
    m_cutAt = -1.0;
    beginSegment(start, m_nextSong, true);
}

void Recorder::beginSegment(double start, const SongInfo& song, bool complete)
{
    if (m_dump != 0) {
        // The running dump ends when the next one starts; its answer finishes its file.
        if (m_current.end <= m_current.start) {
            m_current.end = std::max(m_playbackTime, start);
        }
        m_running.insert(m_dump, m_current);
        m_dump = 0;
    }
    if (m_options.perSong && song.isEmpty() && m_sawTitles) {
        // Adverts and station talk between songs are not kept. A continuous dump ends only
        // when another starts or it is aborted: with no next file, the last one is aborted
        // here, or it would run on through the advert.
        for (auto it = m_running.cbegin(); it != m_running.cend(); ++it) {
            m_mpv->abortCommand(it.key());
        }
        m_current = {};
        return;
    }
    ++m_counter;
    if (!m_runLock || m_runLock->fileName() != recordingfile::runLockPath(m_options.folder, recordingfile::runToken())) {
        // Held while this run writes files in the folder: a later start knows they are not left over.
        m_runLock = std::make_unique<QLockFile>(recordingfile::runLockPath(m_options.folder, recordingfile::runToken()));
        if (!m_runLock->tryLock(0)) {
            qCWarning(lcRecorder) << "cannot lock" << m_runLock->fileName() << m_runLock->error();
        }
    }
    m_current = Segment{
        .tempPath = recordingfile::tempPath(m_options.folder, m_counter, m_extension),
        .song = song,
        .start = std::max(start, 0.0),
        .end = 0.0,
        .complete = complete,
    };
    m_dump = m_mpv->command({u"dump-cache"_s, startArg(start), u"no"_s, m_current.tempPath});
    qCDebug(lcRecorder) << "file from" << startArg(start) << song.display();
    // The cover is asked for as the song starts, so it is there when its file is done; the
    // player asks only for the station it plays, which need not be this one.
    if (m_options.perSong && m_options.writeTags && m_artwork != nullptr && !song.artist.isEmpty() &&
        !song.title.isEmpty()) {
        m_artwork->lookUp(song);
    }
}

void Recorder::onDumpFinished(quint64 id)
{
    if (m_running.contains(id)) {
        finishSegment(m_running.take(id));
    } else if (id == m_dump && m_dump != 0) {
        m_dump = 0;
        Segment segment = m_current;
        if (segment.end <= segment.start) {
            segment.end = std::max(m_cacheTime, m_playbackTime);
        }
        m_current = {};
        finishSegment(segment);
    } else {
        return;
    }
    if (m_state == State::Stopping && m_dump == 0 && m_running.isEmpty()) {
        finishStop();
    }
}

void Recorder::finishSegment(Segment segment)
{
    const QFileInfo temp(segment.tempPath);
    if (segment.tempPath.isEmpty() || !temp.exists() || temp.size() == 0) {
        QFile::remove(segment.tempPath);
        return;
    }
    const bool hasSong = !segment.song.isEmpty();
    const QDateTime now = QDateTime::currentDateTime();
    const recordingfile::Fields fields{.artist = segment.song.artist,
                                       .title = segment.song.title,
                                       .station = m_station.name,
                                       .when = now};
    QString relative = recordingfile::expand(m_options.perSong && hasSong ? m_options.songPattern
                                                                          : m_options.wholePattern,
                                             fields);
    if (m_options.perSong && !segment.complete) {
        relative += u" (incomplete)"_s;
    }
    QString path = recordingfile::uniquePath(m_options.folder, relative, temp.suffix());
    QDir().mkpath(QFileInfo(path).absolutePath());
    if (!QFile::rename(segment.tempPath, path)) {
        // A name the disk refuses (its rules for names, a folder of the pattern that cannot be
        // made): the station and the time, in the recordings folder itself.
        qCWarning(lcRecorder) << "cannot name the recording" << path;
        path = recordingfile::uniquePath(
            m_options.folder, recordingfile::safeName(m_station.name + u' ' + now.toString(u"yyyy-MM-dd HH-mm-ss"_s)),
            temp.suffix());
        if (!QFile::rename(segment.tempPath, path)) {
            qCWarning(lcRecorder) << "cannot name the recording" << path << "either; it stays as" << segment.tempPath;
            return;
        }
    }
    RecordingInfo info{
        .path = path,
        .stationId = m_station.id,
        .stationName = m_station.name,
        .artist = segment.song.artist,
        .title = hasSong ? segment.song.title : QString(),
        .seconds = std::max(0.0, segment.end - segment.start),
        .bytes = 0,
        .finishedAt = now,
        .complete = segment.complete,
        .whole = !m_options.perSong,
    };
    qCInfo(lcRecorder) << "saved" << path;
    ++m_tagging;
    const bool tags = m_options.writeTags;
    if (!tags || !hasSong || m_artwork == nullptr) {
        tagInBackground(info, tags, {});
        return;
    }
    if (const SongArtwork::Art* art = m_artwork->known(segment.song); art != nullptr || m_quitting) {
        tagInBackground(info, tags, art != nullptr ? art->image : QByteArray());
        return;
    }
    // The cover is looked up (the player has usually done it already); the file waits for it
    // a little, then is tagged without one.
    auto* wait = new QObject(this);
    m_coverWaits.insert(wait, info);
    const QString key = SongArtwork::keyOf(segment.song);
    connect(m_artwork, &SongArtwork::found, wait, [this, wait, key](const SongArtwork::Art& art) {
        if (SongArtwork::keyOf(art.song) == key) {
            endCoverWait(wait, art.image);
        }
    });
    QTimer::singleShot(m_stopAsked ? kStoppedCoverWaitMs : kCoverWaitMs, wait,
                       [this, wait] { endCoverWait(wait, {}); });
    m_artwork->lookUp(segment.song);
}

void Recorder::endCoverWait(QObject* wait, const QByteArray& cover)
{
    const auto it = m_coverWaits.find(wait);
    if (it == m_coverWaits.end()) {
        return;
    }
    const RecordingInfo info = it.value();
    m_coverWaits.erase(it);
    wait->deleteLater();
    tagInBackground(info, true, cover);
}

void Recorder::tagInBackground(RecordingInfo info, bool tags, const QByteArray& cover)
{
    // Tagging rewrites the file: off the GUI thread.
    const QPointer<Recorder> self(this);
    QThreadPool::globalInstance()->start([self, info, tags, cover]() mutable {
        if (tags) {
            recordingfile::writeTags(info.path, info, cover);
        }
        info.bytes = QFileInfo(info.path).size();
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, info] {
                if (Recorder* recorder = self.data(); recorder != nullptr) {
                    --recorder->m_tagging;
                    Q_EMIT recorder->recordingFinished(info);
                    recorder->maybeStopped();
                }
            },
            Qt::QueuedConnection);
    });
}

void Recorder::onDropped()
{
    if (m_state == State::Stopping || m_state == State::Idle) {
        return;
    }
    m_cutAt = -1.0;
    m_current.complete = !m_options.perSong;
    if (m_retry >= m_retryDelays.size()) {
        qCWarning(lcRecorder) << "the station stopped answering:" << m_station.name;
        Q_EMIT failed(u"the station stopped answering"_s);
        stop();
        return;
    }
    setState(State::Reconnecting);
    m_retryTimer.start(m_retryDelays.at(m_retry++));
}

void Recorder::stop()
{
    if (m_state == State::Idle || m_state == State::Stopping) {
        return;
    }
    const bool wasRecording = m_state == State::Recording;
    m_stopAsked = true;
    // Songs already waiting for a cover wait no longer than the last one will.
    for (QObject* const wait : m_coverWaits.keys()) {
        QTimer::singleShot(kStoppedCoverWaitMs, wait, [this, wait] { endCoverWait(wait, {}); });
    }
    setState(State::Stopping);
    m_retryTimer.stop();
    m_cutAt = -1.0;
    if (m_dump != 0) {
        if (wasRecording) {
            m_current.complete = m_current.complete && !m_options.perSong;
            m_current.end = std::max(m_cacheTime, m_playbackTime);
        }
        m_mpv->abortCommand(m_dump);
    } else if (m_running.isEmpty()) {
        finishStop();
    }
}

bool Recorder::stopAndWait(int milliseconds)
{
    m_quitting = true;
    // Songs waiting for their covers are tagged without them now, and handed over.
    for (QObject* const wait : m_coverWaits.keys()) {
        endCoverWait(wait, {});
    }
    if (m_state == State::Idle && !m_stopPending && m_tagging == 0) {
        return true;
    }
    if (m_state == State::Idle) {
        // Stopped already, only tagging left: stopped() comes when it is done.
        m_stopPending = true;
    }
    QEventLoop loop;
    bool done = false;
    connect(this, &Recorder::stopped, &loop, [&loop, &done] {
        done = true;
        loop.quit();
    });
    QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
    stop();
    loop.exec();
    if (!done) {
        qCWarning(lcRecorder) << "recording not closed in time at quit";
    }
    return done;
}

void Recorder::finishStop()
{
    m_mpv->command({u"stop"_s});
    // Every file is closed and named.
    m_runLock.reset();
    m_tick.stop();
    setState(State::Idle);
    qCInfo(lcRecorder) << "stopped recording" << m_station.name;
    m_stopPending = true;
    // Never from inside stop(): whoever called it may connect to stopped() just after.
    QMetaObject::invokeMethod(this, &Recorder::maybeStopped, Qt::QueuedConnection);
}

void Recorder::maybeStopped()
{
    // stopped() comes after the last file's recordingFinished(), which waits for its tags.
    if (m_stopPending && m_tagging == 0) {
        m_stopPending = false;
        Q_EMIT stopped();
    }
}

} // namespace radiobox::services
