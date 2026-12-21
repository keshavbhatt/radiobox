#pragma once

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariant>

/// What Settings, the welcome and the tray need beyond the window's own sources: the stored
/// choices, and the facts the Settings pages show (the station list's age, the sound outputs,
/// the hidden stations). The app keeps every value in its settings file; the services follow.
namespace radiobox::ui::model {

/// One stored choice. Each is a bool unless said otherwise.
enum class Option
{
    PlayLastStation,
    /// Start at 50% instead of as it was left.
    StartAtHalfVolume,
    /// QString: the output's name; "auto" follows the desktop.
    AudioDevice,
    LoudnessLevelling,
    FadeBetweenStations,
    /// int: 0 short, 1 normal, 2 long.
    Buffer,
    LightStream,
    /// QString: the folder; empty for the usual one.
    RecordingFolder,
    RecordingPerSong,
    /// QString: as {artist} - {title}.
    RecordingNamePattern,
    RecordingKeepMargin,
    RecordingSkipIncomplete,
    DailyUpdate,
    /// QString: a two-letter country code; empty for the desktop's region.
    HomeCountry,
    HideDead,
    OnePerStation,
    SearchOnline,
    ReportPlays,
    SongCovers,
    /// int: days.
    KeepSongsDays,
    CloseToTray,
    CloseNoteOff,
    StartWithComputer,
    StartInTray,
    NotifySong,
    NotifyRecording,
    WelcomeDone,
    /// QStringList: style keys chosen in the welcome.
    Tastes,
    /// QString: the accent colour's name, "robin" (the app's own) first.
    Accent,
    /// Now playing takes the colours of the song's cover behind the page.
    CoverColours,
    /// Now playing, the playing bar under it, the app's tile at the top of the rail and the small
    /// player take their accent from the song's cover.
    CoverAccent,
};

/// The station list on this computer, as Settings, Stations says it.
struct StationListInfo
{
    int stations = 0;
    QDateTime updatedAt;
    bool updating = false;
    /// The last update asked for did not get through.
    bool failed = false;
    /// While updating: the stations of the new list read so far.
    int readSoFar = 0;
};

/// A sound output, as the player lists them.
struct AudioOutput
{
    QString name;
    QString description;
};

/// A station the listener chose never to show.
struct HiddenStation
{
    QString id;
    QString name;
    QDateTime hiddenAt;
};

class Options : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Options)

public:
    using QObject::QObject;
    ~Options() override = default;

    [[nodiscard]] virtual QVariant value(Option option) const = 0;
    /// Stores the choice; it acts at once.
    virtual void setValue(Option option, const QVariant& value) = 0;

    [[nodiscard]] virtual StationListInfo stationList() const = 0;
    /// Fetches the whole list again now; stationListChanged() follows.
    virtual void updateStationList() = 0;
    /// The outputs other than the desktop's own choice.
    [[nodiscard]] virtual QList<AudioOutput> audioOutputs() const = 0;
    [[nodiscard]] virtual QList<HiddenStation> hiddenStations() const = 0;
    /// The station is shown again.
    virtual void showStation(const QString& id) = 0;
    /// Where recordings go when no folder was chosen.
    [[nodiscard]] virtual QString defaultRecordingFolder() const = 0;
    /// The desktop's region, as a two-letter code; never looked up from the network.
    [[nodiscard]] virtual QString desktopCountry() const = 0;

Q_SIGNALS:
    void changed(radiobox::ui::model::Option option);
    void stationListChanged();
    /// An update started with Update now is done: the list holds `stations`.
    void stationListUpdated(int stations);
    void audioOutputsChanged();
    void hiddenStationsChanged();
    /// A choice could not be carried out and was put back, said in plain words: the window
    /// shows it as a toast.
    void problem(const QString& text);
};

} // namespace radiobox::ui::model
