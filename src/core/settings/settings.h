#pragma once

#include <QJsonObject>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringView>
#include <QVariant>

namespace radiobox::core {

/// The app's settings, typed, over one INI file (~/.config/ktechpit/radiobox.conf on Linux, the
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

    /// Every key of settings_keys.h set to a value of its own, for a full backup.
    [[nodiscard]] QJsonObject exported() const;
    /// Takes the values of a full backup. Keys this version does not know are left out, and so
    /// are those that belong to one computer: the sound output, the recordings folder, starting
    /// with the computer, and whether the welcome and What's new were seen. A change shows from
    /// the next start. Returns how many values were taken.
    int imported(const QJsonObject& values);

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
    /// The visualizer: "bars", "wave", "mirror", "glow", "ring", "lights" or "off".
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

    /// "Play the last station" when Radiobox starts (P11).
    [[nodiscard]] bool playLastStation() const;
    void setPlayLastStation(bool play);
    /// "Get covers for songs": the artist and title go to MusicBrainz, then to the iTunes and Deezer searches when it has no cover (P5).
    [[nodiscard]] bool songCovers() const;
    void setSongCovers(bool get);
    /// Favourites as a list rather than cards, as last chosen.
    [[nodiscard]] bool favouritesAsList() const;
    void setFavouritesAsList(bool list);
    /// History on its Songs rather than its Stations, as last shown.
    [[nodiscard]] bool historyShowsSongs() const;
    void setHistoryShowsSongs(bool songs);
    /// The window's size, place and whether it filled the screen, as QWidget::saveGeometry()
    /// gives them; empty before the first quit. Kept as text, and never taken from another
    /// computer's settings.
    [[nodiscard]] QByteArray windowGeometry() const;
    void setWindowGeometry(const QByteArray& geometry);

    // Settings pages, the welcome and the desktop (settings_desk.cpp).
    /// The loudness Radiobox starts with: as it was left, or always 50%.
    [[nodiscard]] bool startAtHalfVolume() const;
    void setStartAtHalfVolume(bool half);
    /// "Update the list every day".
    [[nodiscard]] bool dailyUpdate() const;
    void setDailyUpdate(bool on);
    /// The country Home shows stations from, as an ISO code; empty: the desktop's region.
    [[nodiscard]] QString homeCountry() const;
    void setHomeCountry(const QString& code);
    /// "Hide stations that do not answer".
    [[nodiscard]] bool hideDead() const;
    void setHideDead(bool hide);
    /// "Show each station once".
    [[nodiscard]] bool onePerStation() const;
    void setOnePerStation(bool once);
    /// "Search the online list too": typed searches go to radio-browser.info.
    [[nodiscard]] bool searchOnline() const;
    void setSearchOnline(bool on);
    /// "Count my plays in the station list".
    [[nodiscard]] bool reportPlays() const;
    void setReportPlays(bool on);
    /// How many days of song history are kept.
    [[nodiscard]] int keepSongsDays() const;
    void setKeepSongsDays(int days);
    static constexpr int kMostKeepSongsDays = 365;
    /// "Keep playing in the tray when the window is closed".
    [[nodiscard]] bool closeToTray() const;
    void setCloseToTray(bool on);
    /// "Do not tell me again" on the note shown when the window closes to the tray.
    [[nodiscard]] bool closeNoteOff() const;
    void setCloseNoteOff(bool off);
    [[nodiscard]] bool startWithComputer() const;
    void setStartWithComputer(bool on);
    [[nodiscard]] bool startInTray() const;
    void setStartInTray(bool on);
    /// "Tell me when the song changes".
    [[nodiscard]] bool notifySong() const;
    void setNotifySong(bool on);
    /// "Tell me when a recording is saved".
    [[nodiscard]] bool notifyRecording() const;
    void setNotifyRecording(bool on);
    /// The welcome was shown (it shows once per profile).
    [[nodiscard]] bool welcomeDone() const;
    void setWelcomeDone(bool done);
    /// The styles chosen in the welcome, as style keys ("jazz").
    [[nodiscard]] QStringList tastes() const;
    void setTastes(const QStringList& styles);
    /// The size of text and controls: 1.0, 1.1, 1.25 or 1.5.
    [[nodiscard]] double textSize() const;
    void setTextSize(double size);
    /// The accent colour's name ("robin", "blue"); the window brings an unknown one back to Robin.
    [[nodiscard]] QString accent() const;
    void setAccent(const QString& name);
    /// Now playing takes the colours of the song's cover behind the page (on unless turned off:
    /// owner, 2026-12-21).
    [[nodiscard]] bool coverColours() const;
    void setCoverColours(bool on);
    /// The player (Now playing, the playing bar under it, the small player) takes its accent from
    /// the song's cover (on unless turned off: owner, 2026-12-21).
    [[nodiscard]] bool coverAccent() const;
    void setCoverAccent(bool on);

Q_SIGNALS:
    /// Any key from settings_keys.h was given a new value.
    void valueChanged(const QString& key);
    void themeChanged(radiobox::core::Settings::Theme theme);
    void showOtherAppsChanged(bool show);
    void volumeChanged(int volume);
    void mutedChanged(bool muted);
    void bufferChanged(radiobox::core::Settings::Buffer buffer);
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

} // namespace radiobox::core
