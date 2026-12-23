#pragma once

#include <QObject>
#include <QProcessEnvironment>
#include <QString>
#include <QUrl>

#include <memory>

namespace radiobox::platform {

/// What the desktop's media controls show of the station and the song.
struct NowPlaying
{
    QString title;
    QString artist;
    QString station;
    /// The song's cover, else the station's logo. A local file works everywhere.
    QUrl artUrl;

    friend bool operator==(const NowPlaying&, const NowPlaying&) = default;
};

/// The app as the desktop's media controls see it: the state the app sets, and what the
/// listener asks for from the desktop (media keys, the panel's player, a phone connector)
/// as signals. It knows nothing of the player: the app connects the two.
///
/// publish() puts it on the desktop: MPRIS on Linux when the build has Qt D-Bus. Other systems
/// get their own backend behind the same class later (the system media overlay on Windows).
class MediaControls : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(MediaControls)

public:
    enum class Status
    {
        Stopped,
        Playing,
        Paused,
    };
    Q_ENUM(Status)

    /// How the app is named to the desktop. These come from the app's identity
    /// (src/app/version.h.in), never written here.
    struct Identity
    {
        /// The last part of the bus name: org.mpris.MediaPlayer2.<name>.
        QString name;
        QString displayName;
        /// The desktop file's name without ".desktop".
        QString desktopEntry;
    };

    explicit MediaControls(Identity identity, QObject* parent = nullptr);
    ~MediaControls() override;

    /// The Identity name the sandbox lets the app own without asking: the Flatpak's app id
    /// (FLATPAK_ID), else the snap's instance name (SNAP_INSTANCE_NAME), else appName.
    [[nodiscard]] static QString busName(const QProcessEnvironment& environment, const QString& appName);

    /// Shows the app in the desktop's media controls. False when this build or system has no
    /// way to (no D-Bus, no session bus, the name refused); the app works on without them.
    bool publish();
    [[nodiscard]] bool isPublished() const { return m_backend != nullptr; }

    [[nodiscard]] const Identity& identity() const { return m_identity; }

    [[nodiscard]] Status status() const { return m_status; }
    void setStatus(Status status);
    [[nodiscard]] const NowPlaying& nowPlaying() const { return m_now; }
    void setNowPlaying(const NowPlaying& now);
    /// 0 to 1.
    [[nodiscard]] double volume() const { return m_volume; }
    void setVolume(double volume);
    [[nodiscard]] bool canGoNext() const { return m_canGoNext; }
    void setCanGoNext(bool can);
    [[nodiscard]] bool canGoPrevious() const { return m_canGoPrevious; }
    void setCanGoPrevious(bool can);
    /// Something to play: a station is chosen.
    [[nodiscard]] bool canPlay() const { return !m_now.station.isEmpty(); }
    /// Counts up each time the song (or station) changes, for the desktop's track id.
    [[nodiscard]] int track() const { return m_track; }

Q_SIGNALS:
    /// Any of the state above changed.
    void changed();

    // What the desktop asks for. The app does it, then sets the state that follows.
    void raiseRequested();
    void quitRequested();
    void playRequested();
    void pauseRequested();
    void playPauseRequested();
    void stopRequested();
    void nextRequested();
    void previousRequested();
    /// 0 to 1.
    void volumeRequested(double volume);

private:
    Identity m_identity;
    Status m_status = Status::Stopped;
    NowPlaying m_now;
    double m_volume = 1.0;
    bool m_canGoNext = false;
    bool m_canGoPrevious = false;
    int m_track = 0;
    std::unique_ptr<QObject> m_backend;
};

} // namespace radiobox::platform
