#pragma once

#include "services/player/recording_file.h"
#include "services/player/song_artwork.h"
#include "services/player/station.h"

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <memory>

class QLockFile;

namespace radiobox::services {

class MpvHandle;
class RepeatedTitleFilter;

/// How and where to record (Settings: Recording).
struct RecordingOptions
{
    QString folder;
    /// One file per song, cut where the title changes; otherwise one file until Stop.
    bool perSong = true;
    /// Name patterns, see recordingfile::expand().
    QString songPattern = QStringLiteral("{artist} - {title}");
    QString wholePattern = QStringLiteral("{station} {date} {time}");
    /// Seconds kept before and after each song, as titles change a little early or late.
    int marginSeconds = 3;
    /// Leave out the song that was already playing when recording began.
    bool skipIncompleteFirst = true;
    bool writeTags = true;
};

/// Records a station on its own connection, apart from the player, so recording goes on when
/// the listener changes station, and a station can be recorded while another plays. The sound
/// is saved as the station sends it: libmpv's cache is written out with dump-cache, without
/// decoding into a file or encoding again.
///
/// Per song, each file runs from a few seconds before the title changed to a few seconds after
/// the next change; text that is no song (adverts, the station's name) gives no file.
class Recorder : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Recorder)
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(int elapsedSeconds READ elapsedSeconds NOTIFY elapsedChanged)

public:
    enum class State
    {
        Idle,
        Connecting,
        Recording,
        Reconnecting,
        Stopping,
    };
    Q_ENUM(State)

    explicit Recorder(QObject* parent = nullptr);
    ~Recorder() override;

    void setClientName(const QString& name, const QString& version);
    /// Pauses before each new connection after the stream dropped; when they run out the
    /// recording ends with failed().
    void setRetryDelays(const QList<int>& delaysMs) { m_retryDelays = delaysMs; }
    /// Where song files get the cover embedded in their tags from (R2); none without it.
    void setArtwork(SongArtwork* artwork) { m_artwork = artwork; }

    /// Starts recording; false (and failed()) when the player library is missing or the
    /// station has no stream. A recording already running is stopped first.
    bool start(const radiobox::services::Station& station, const radiobox::services::RecordingOptions& options);
    /// Ends the recording; the last file arrives with recordingFinished(), then stopped().
    void stop();
    /// For quitting: stops and waits here, at most this long, until every file is closed,
    /// renamed and tagged (with a cover only if it is already known). False when time ran out.
    bool stopAndWait(int milliseconds);

    [[nodiscard]] State state() const { return m_state; }
    [[nodiscard]] bool isActive() const { return m_state != State::Idle; }
    [[nodiscard]] const Station& station() const { return m_station; }
    [[nodiscard]] const RecordingOptions& options() const { return m_options; }
    /// Seconds since start(), for "Recording 04:12".
    [[nodiscard]] int elapsedSeconds() const;
    /// The song being recorded now; empty between songs or on a station without titles.
    [[nodiscard]] const SongInfo& song() const { return m_song; }

Q_SIGNALS:
    void stateChanged(radiobox::services::Recorder::State state);
    void elapsedChanged(int seconds);
    void songChanged(const radiobox::services::SongInfo& song);
    /// A file is complete and named (and tagged when it could be).
    void recordingFinished(const radiobox::services::RecordingInfo& info);
    void failed(const QString& reason);
    /// Stop() is done: every file is closed. Always comes after stop() has returned.
    void stopped();

private:
    struct Segment
    {
        QString tempPath;
        SongInfo song;
        double start = 0.0;
        double end = 0.0;
        bool complete = true;
    };

    bool ensureHandle();
    void setState(State state);
    void load();
    void onPlaybackRestarted();
    void onCodec(quint64 id, int error, const QVariant& codec);
    void onMetadata(const QVariantMap& metadata);
    void onCacheTime(double cacheTime);
    void beginSegment(double start, const SongInfo& song, bool complete);
    void cutNow();
    void onDumpFinished(quint64 id);
    void finishSegment(Segment segment);
    void tagInBackground(RecordingInfo info, bool tags, const QByteArray& cover);
    /// A song's file stops waiting for its cover: tagged with `cover` (none when empty).
    void endCoverWait(QObject* wait, const QByteArray& cover);
    void onDropped();
    void finishStop();
    void maybeStopped();

    std::unique_ptr<MpvHandle> m_mpv;
    std::unique_ptr<RepeatedTitleFilter> m_filler;
    QPointer<SongArtwork> m_artwork;
    QByteArray m_userAgent;
    QList<int> m_retryDelays{2000, 4000, 8000};
    State m_state = State::Idle;
    Station m_station;
    RecordingOptions m_options;
    QString m_extension;
    QElapsedTimer m_since;
    QTimer m_tick;
    QTimer m_retryTimer;
    int m_retry = 0;
    int m_counter = 0;
    int m_tagging = 0;
    bool m_stopPending = false;
    /// Quitting: files are tagged at once, without waiting for a cover.
    bool m_quitting = false;
    /// Stop was asked: songs still waiting for a cover wait less.
    bool m_stopAsked = false;

    SongInfo m_song;
    bool m_sawTitles = false;
    double m_playbackTime = 0.0;
    double m_cacheTime = 0.0;
    /// Where the title changed, waiting until the cache holds the margin after it.
    double m_cutAt = -1.0;
    double m_changedAt = 0.0;
    SongInfo m_nextSong;

    quint64 m_codecRead = 0;
    quint64 m_dump = 0;
    Segment m_current;
    QHash<quint64, Segment> m_running;
    /// This run's lock in the folder it writes to, while it has files there.
    std::unique_ptr<QLockFile> m_runLock;
    /// Songs' files waiting for their covers, by the object that waits.
    QHash<QObject*, RecordingInfo> m_coverWaits;
};

} // namespace radiobox::services

Q_DECLARE_METATYPE(radiobox::services::RecordingOptions)
