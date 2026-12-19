#pragma once

#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringView>
#include <QVariant>

namespace radiobird::core {

/// The app's settings, typed, over one INI file (~/.config/ktechpit/radiobird.conf on Linux, the
/// profile's own file with --profile). Every key is in settings_keys.h; every default is in one
/// table in settings.cpp. A setter writes and signals only when the value changes.
class Settings : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Settings)

public:
    enum class Theme
    {
        System,
        Light,
        Dark,
    };
    Q_ENUM(Theme)

    /// How much of a stream is held before and while playing (Settings: Buffer).
    enum class Buffer
    {
        Short,
        Normal,
        Long,
    };
    Q_ENUM(Buffer)

    static constexpr int kMinVolume = 0;
    static constexpr int kMaxVolume = 100;

    /// The settings file of the running application name (see core/app_paths.h).
    explicit Settings(QObject* parent = nullptr);
    /// Reads and writes `file` (tests).
    explicit Settings(const QString& file, QObject* parent = nullptr);
    ~Settings() override;

    [[nodiscard]] QString fileName() const { return m_store.fileName(); }
    void sync() { m_store.sync(); }

    /// The default of a key from settings_keys.h; invalid for an unknown key.
    [[nodiscard]] static QVariant defaultValue(QStringView key);

    [[nodiscard]] Theme theme() const;
    void setTheme(Theme theme);
    /// The "More apps from Ktechpit" strip in About and What's new.
    [[nodiscard]] bool showOtherApps() const;
    void setShowOtherApps(bool show);
    /// 0 to 100; values outside are clamped.
    [[nodiscard]] int volume() const;
    void setVolume(int volume);
    /// The version whose What's new was last shown; empty before the first.
    [[nodiscard]] QString whatsNewSeen() const;
    void setWhatsNewSeen(const QString& version);

    // Playing and sound.
    [[nodiscard]] bool muted() const;
    void setMuted(bool muted);
    [[nodiscard]] Buffer buffer() const;
    void setBuffer(Buffer buffer);
    [[nodiscard]] bool fadeBetweenStations() const;
    void setFadeBetweenStations(bool fade);
    [[nodiscard]] bool preferLightStream() const;
    void setPreferLightStream(bool prefer);
    /// mpv's name of the output device; "auto" follows the desktop.
    [[nodiscard]] QString audioDevice() const;
    void setAudioDevice(const QString& name);
    /// "Same loudness on every station".
    [[nodiscard]] bool loudnessLevelling() const;
    void setLoudnessLevelling(bool on);
    /// The equalizer as one JSON object (services/player/equalizer.h documents it); empty
    /// before the listener first touches it. A backup can carry it as it is.
    [[nodiscard]] QByteArray equalizer() const;
    void setEqualizer(const QByteArray& json);
    /// The visualizer: "bars", "wave" or "off".
    [[nodiscard]] QString visualizer() const;
    void setVisualizer(const QString& mode);
    /// The minutes the sleep timer was last started with, 1 to a day.
    [[nodiscard]] int sleepMinutes() const;
    void setSleepMinutes(int minutes);
    static constexpr int kMostSleepMinutes = 24 * 60;

    // Recording.
    /// The folder recordings go to; empty means the default (Music/<app name>).
    [[nodiscard]] QString recordingFolder() const;
    void setRecordingFolder(const QString& folder);
    /// One file per song (true) or one file until Stop.
    [[nodiscard]] bool recordingPerSong() const;
    void setRecordingPerSong(bool perSong);
    /// The file name pattern of a song, as {artist} - {title}.
    [[nodiscard]] QString recordingNamePattern() const;
    void setRecordingNamePattern(const QString& pattern);
    /// Keep a few seconds before and after each song.
    [[nodiscard]] bool recordingKeepMargin() const;
    void setRecordingKeepMargin(bool keep);
    /// Leave out songs that did not play from their start.
    [[nodiscard]] bool recordingSkipIncomplete() const;
    void setRecordingSkipIncomplete(bool skip);

    /// The wake-up alarm as one JSON object (services/player/alarm_clock.h documents it).
    [[nodiscard]] QByteArray alarm() const;
    void setAlarm(const QByteArray& json);

    /// "Play the last station" when Radiobird starts (P11).
    [[nodiscard]] bool playLastStation() const;
    void setPlayLastStation(bool play);
    /// "Get covers for songs": the artist and title go to MusicBrainz (P5).
    [[nodiscard]] bool songCovers() const;
    void setSongCovers(bool get);
    /// Favourites as a list rather than cards, as last chosen.
    [[nodiscard]] bool favouritesAsList() const;
    void setFavouritesAsList(bool list);

Q_SIGNALS:
    void themeChanged(radiobird::core::Settings::Theme theme);
    void showOtherAppsChanged(bool show);
    void volumeChanged(int volume);
    void mutedChanged(bool muted);
    void bufferChanged(radiobird::core::Settings::Buffer buffer);
    void fadeBetweenStationsChanged(bool fade);
    void preferLightStreamChanged(bool prefer);
    void audioDeviceChanged(const QString& name);
    void loudnessLevellingChanged(bool on);
    void songCoversChanged(bool get);

private:
    [[nodiscard]] QVariant read(QStringView key) const;
    void write(QStringView key, const QVariant& value);
    /// Writes and answers true when the value changed.
    bool writeBool(QStringView key, bool value);

    QSettings m_store;
};

} // namespace radiobird::core
