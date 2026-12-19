#pragma once

#include "services/player/mpv_handle.h"
#include "services/player/song_title.h"
#include "services/player/station.h"

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QUrl>

#include <memory>

namespace radiobird::services {

class Equalizer;
class RepeatedTitleFilter;
class SoundChain;
class StreamResolver;
class Visualizer;

/// The radio player: one libmpv player behind a small surface. play() a Station, stop(),
/// volume and mute; the song, the stream facts and one state for the playing bar. When a
/// stream drops it is fetched again with growing pauses, then the station's next stream is
/// tried, and when none answers the state is NotAnswering until retry().
///
/// Every signal arrives on the thread the player lives in (the GUI thread); nothing here
/// waits on the network or on libmpv.
class Player : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Player)
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(bool muted READ isMuted WRITE setMuted NOTIFY mutedChanged)
    Q_PROPERTY(bool loudnessLevelling READ isLoudnessLevelling WRITE setLoudnessLevelling NOTIFY
                   loudnessLevellingChanged)
    Q_PROPERTY(int streamIndex READ streamIndex NOTIFY streamIndexChanged)
    Q_PROPERTY(QString audioDevice READ audioDevice WRITE setAudioDevice NOTIFY audioDeviceChanged)

public:
    /// The playing bar's states. "No titles from the station" is Playing with an empty song();
    /// recording is the Recorder's own state.
    enum class State
    {
        Idle,         ///< Nothing played since the app started.
        Stopped,      ///< A station is chosen and not playing.
        Connecting,   ///< Reaching the station, before the first sound.
        Playing,      ///< Sound is coming out.
        Reconnecting, ///< The stream dropped or stalled; getting it back without being asked.
        NotAnswering, ///< No stream of the station answered; retry() tries again.
    };
    Q_ENUM(State)

    /// Why no stream of the station answered (NotAnswering), for the words the listener sees.
    enum class Failure
    {
        None,
        /// No answer in time, or the connection broke.
        NoAnswer,
        /// The station's server said no (HTTP 401, 403, 451).
        Refused,
        /// The address is gone (HTTP 404, 410).
        Gone,
        /// The address answers with no sound: a web page, an empty playlist, an unknown format.
        NotSound,
    };
    Q_ENUM(Failure)

    /// How long to wait for a station, and how hard to try.
    struct Retry
    {
        /// Pauses before each new try of a stream that played and dropped. A stream that never
        /// played gets the first pause only, then the next stream is tried; one that never
        /// played and timed out, refused or is gone is not tried again.
        QList<int> delaysMs{1000, 2000, 4000};
        /// No sound this long after connecting counts as a failed try.
        int connectTimeoutMs = 15000;
        /// A stall shorter than this is not shown as Reconnecting.
        int stallMs = 2000;
    };

    /// Short starts sooner, Long stutters less on a poor connection (Settings: Buffer).
    enum class Buffer
    {
        Short,
        Normal,
        Long,
    };
    Q_ENUM(Buffer)

    struct AudioDevice
    {
        QString name;
        QString description;
    };

    explicit Player(QObject* parent = nullptr);
    ~Player() override;

    /// False when libmpv could not be loaded or started; errorText() says why.
    [[nodiscard]] bool isAvailable() const;
    [[nodiscard]] QString errorText() const { return m_error; }

    /// mpv's audio output by name ("null" plays nothing, for tests). Before the first play().
    void setAudioOutput(const QString& name);
    /// Sent to stations as the User-Agent, and the name in the desktop's volume mixer.
    void setClientName(const QString& name, const QString& version);
    void setRetry(const Retry& retry) { m_retry = retry; }
    void setBuffer(Buffer buffer);
    /// Try a station's lightest stream first (Settings: Use the lighter stream).
    void setPreferLightStream(bool prefer) { m_preferLight = prefer; }
    /// Fade out the old station and in the new one when changing station.
    void setFadeBetweenStations(bool fade) { m_fadeBetween = fade; }

    [[nodiscard]] State state() const { return m_state; }
    /// Why the station is NotAnswering: the one reason every stream gave, else NoAnswer.
    [[nodiscard]] Failure failure() const { return m_failure; }
    [[nodiscard]] const Station& station() const { return m_station; }
    /// The song now playing; empty when the station sends no title or a filler.
    [[nodiscard]] const SongInfo& song() const { return m_song; }
    /// How the music catalogue knew `song` (SongArtwork's answer): enough songs of this station
    /// known only title first, and its titles are read title first until another station plays.
    void noteSongMatch(const SongInfo& song, TitleOrder::Match match);
    [[nodiscard]] bool readsTitleFirst() const { return m_titleOrder.isTitleFirst(); }
    [[nodiscard]] const StreamFacts& facts() const { return m_facts; }
    /// The station's name as its stream gives it (ICY name); empty when it gives none.
    [[nodiscard]] QString streamName() const { return m_streamName; }
    /// The stream addresses being tried, playlists opened, in order; streamIndex() is current.
    [[nodiscard]] const QList<QUrl>& streams() const { return m_candidates; }
    [[nodiscard]] int streamIndex() const { return m_streamIndex; }
    [[nodiscard]] QUrl currentUrl() const;

    [[nodiscard]] int volume() const;
    void setVolume(int volume);
    [[nodiscard]] bool isMuted() const;
    void setMuted(bool muted);
    [[nodiscard]] bool isLoudnessLevelling() const;
    void setLoudnessLevelling(bool on);
    /// The listener's own volume for the playing station, in dB (P9).
    void setStationVolumeOffset(double db);

    [[nodiscard]] Equalizer* equalizer() const { return m_equalizer; }
    /// The visualizer's data source, made with the player.
    [[nodiscard]] Visualizer* visualizer();
    /// Whether streams load with the visualizer's graph (default on). Takes effect at the next
    /// load, never on a stream already playing.
    void setVisualizerGraph(bool on);
    [[nodiscard]] bool hasVisualizerGraph() const { return !m_graph.isEmpty(); }

    [[nodiscard]] QList<AudioDevice> audioDevices() const { return m_devices; }
    [[nodiscard]] QString audioDevice() const { return m_device; }
    void setAudioDevice(const QString& name);

    /// The volume factor 0 to 1 the sleep timer and the alarm move (the listener's volume is
    /// left alone); fadeTo() moves it over a time.
    [[nodiscard]] double fade() const;
    void setFade(double factor);
    void fadeTo(double factor, int milliseconds);

    /// The libmpv player, for the visualizer only.
    [[nodiscard]] MpvHandle* mpv() const { return m_mpv; }

public Q_SLOTS:
    void play(const radiobird::services::Station& station);
    /// play() from silence, getting louder over `rampMs` from the station's first sound: the
    /// alarm's slow start. A station that never sounds (not answering, stopped, replaced)
    /// leaves the fade at full for whatever plays next.
    void playRampingUp(const radiobird::services::Station& station, int rampMs);
    /// The current station again, from its first stream.
    void retry();
    void stop();
    /// Fetch the current stream again now: after the computer wakes or the network returns.
    void reconnect();
    /// Play the station's stream at this index (the listener chose it).
    void selectStream(int index);
    /// A newer address of the station playing, learnt after play() (the directory's answer):
    /// tried next when the current stream fails, at once when the station gave up already.
    void addStream(const QUrl& url);

Q_SIGNALS:
    void stateChanged(radiobird::services::Player::State state);
    void stationChanged(const radiobird::services::Station& station);
    void songChanged(const radiobird::services::SongInfo& song);
    void factsChanged(const radiobird::services::StreamFacts& facts);
    void streamNameChanged(const QString& name);
    void streamIndexChanged(int index);
    void volumeChanged(int volume);
    void mutedChanged(bool muted);
    void loudnessLevellingChanged(bool on);
    void audioDevicesChanged();
    void audioDeviceChanged(const QString& name);
    void fadeFinished(double factor);
    /// A stream of a station answered with sound (works) or failed every try (does not), for
    /// the catalogue to mark stations alive or dead.
    void streamChecked(const QString& stationId, const QUrl& url, bool works);
    /// No stream of the station answered.
    void stationNotAnswering(const QString& stationId);
    /// The station's loudness (LUFS) as measured, so the next start levels it at once.
    void loudnessMeasured(const QString& stationId, double lufs);
    /// Milliseconds from play() to the first sound, for diagnostics.
    void firstSound(qint64 milliseconds);

private:
    void ensureStarted();
    void setState(State state);
    void startCandidate();
    void load(const QUrl& url);
    void halt();
    void attemptFailed(const QString& reason, Failure failure = Failure::NoAnswer);
    void onEnded(const MpvHandle::EndFile& end);
    void onLog(const QString& prefix, const QString& text);
    void onHlsVariant(const QUrl& master, const QUrl& variant);
    void onPlaybackRestarted();
    void onProperty(const QString& name, const QVariant& value);
    void onMetadata(const QVariantMap& metadata);
    void onTrack(const QVariantMap& track);
    void reportLoudness();
    void setSong(const SongInfo& song);

    MpvHandle* m_mpv = nullptr;
    Equalizer* m_equalizer = nullptr;
    SoundChain* m_sound = nullptr;
    StreamResolver* m_resolver = nullptr;
    /// Looks at an HLS address beside the player, for a master's one variant.
    StreamResolver* m_hls = nullptr;
    Visualizer* m_visualizer = nullptr;
    /// The lavfi-complex mpv has; changed only as a stream loads (ADR-008).
    QString m_graph;
    bool m_graphWanted = true;
    bool m_coreIdle = true;
    std::unique_ptr<RepeatedTitleFilter> m_filler;
    TitleOrder m_titleOrder;
    QString m_error;
    bool m_started = false;
    QString m_audioOutput;
    QByteArray m_userAgent;
    QByteArray m_clientName;
    Buffer m_buffer = Buffer::Normal;
    Retry m_retry;
    bool m_preferLight = false;
    bool m_fadeBetween = true;
    bool m_fadeInPending = false;
    QPointer<QObject> m_fadeWait;
    /// The slow start the next play() takes, and the one waiting for this station's first sound.
    int m_nextRampMs = 0;
    int m_rampMs = 0;

    State m_state = State::Idle;
    Station m_station;
    QList<QUrl> m_candidates;
    int m_streamIndex = 0;
    int m_attempt = 0;
    bool m_streamPlayed = false;
    /// What the server said about the stream being opened (from mpv's log).
    Failure m_attemptFailure = Failure::NoAnswer;
    /// Counts loads and halts, so an answer about an older load is dropped.
    quint64 m_loads = 0;
    /// Why each stream given up on failed.
    QList<Failure> m_failures;
    Failure m_failure = Failure::None;
    /// Addresses mpv could not read, fetched to see whether they are playlists.
    QList<QUrl> m_byContent;
    /// HLS addresses: by name, by what they sent, and the variants chosen.
    /// Reconnecting because a playing stream stopped moving, its load still running.
    bool m_stalled = false;
    /// From a halt until the next file starts: mpv's news is of a stream given up on.
    bool m_halted = false;
    QList<QUrl> m_hlsUrls;
    /// HLS addresses whose playlist FFmpeg must fetch itself, and whether the one loading is
    /// read once.
    QSet<QUrl> m_hlsTwoFetches;
    bool m_hlsOneFetch = false;
    bool m_stationReported = false;
    int m_mpvQueued = 0;
    QTimer m_retryTimer;
    QTimer m_connectTimer;
    QTimer m_stallTimer;
    QElapsedTimer m_playClock;

    SongInfo m_song;
    StreamFacts m_facts;
    QString m_streamName;
    int m_measuredBitrate = 0;
    int m_statedBitrate = 0;
    QList<AudioDevice> m_devices;
    QString m_device = QStringLiteral("auto");
};

} // namespace radiobird::services

Q_DECLARE_METATYPE(radiobird::services::Player::State)
