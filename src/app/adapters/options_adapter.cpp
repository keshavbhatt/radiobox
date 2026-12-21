#include "app/adapters/options_adapter.h"

#include "app/adapters/catalogue_adapter.h"
#include "core/settings/settings.h"
#include "core/settings/settings_keys.h"
#include "platform/autostart.h"
#include "services/catalogue/catalogue.h"
#include "services/catalogue/catalogue_reader.h"
#include "services/library/history.h"
#include "services/player/player.h"
#include "services/player/song_artwork.h"

#include <QDir>
#include <QLocale>
#include <QStandardPaths>

#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;
using Option = radiobox::ui::model::Option;

namespace radiobox::app {

namespace keys = core::keys;

namespace {

constexpr int kDayMs = 24 * 60 * 60 * 1000;
constexpr auto kAll = {Option::PlayLastStation,
                       Option::StartAtHalfVolume,
                       Option::AudioDevice,
                       Option::LoudnessLevelling,
                       Option::FadeBetweenStations,
                       Option::Buffer,
                       Option::LightStream,
                       Option::RecordingFolder,
                       Option::RecordingPerSong,
                       Option::RecordingNamePattern,
                       Option::RecordingKeepMargin,
                       Option::RecordingSkipIncomplete,
                       Option::DailyUpdate,
                       Option::HomeCountry,
                       Option::HideDead,
                       Option::OnePerStation,
                       Option::SearchOnline,
                       Option::ReportPlays,
                       Option::SongCovers,
                       Option::KeepSongsDays,
                       Option::CloseToTray,
                       Option::CloseNoteOff,
                       Option::StartWithComputer,
                       Option::StartInTray,
                       Option::NotifySong,
                       Option::NotifyRecording,
                       Option::WelcomeDone,
                       Option::Tastes,
                       Option::Accent,
                       Option::CoverColours,
                       Option::CoverAccent};

} // namespace

OptionsAdapter::OptionsAdapter(core::Settings& settings, services::catalogue::Catalogue& catalogue,
                               CatalogueAdapter& stations, services::Player& player,
                               services::library::History& history, services::SongArtwork& artwork, QObject* parent)
    : Options(parent)
    , m_settings(settings)
    , m_catalogue(catalogue)
    , m_stations(stations)
    , m_player(player)
    , m_history(history)
    , m_artwork(artwork)
{
    for (const Option option : kAll) {
        m_options.insert(keyOf(option).toString(), option);
    }
    connect(&m_settings, &core::Settings::valueChanged, this, [this](const QString& key) {
        if (const auto it = m_options.constFind(key); it != m_options.cend()) {
            apply(*it);
            Q_EMIT changed(*it);
        }
    });
    for (const Option option : {Option::DailyUpdate, Option::HomeCountry, Option::HideDead, Option::SearchOnline,
                                Option::ReportPlays, Option::Tastes, Option::KeepSongsDays}) {
        apply(option);
    }
    // "Start with the computer" is written only when it is changed: every profile shares the
    // one autostart entry, and a scratch profile must not take it away.
    m_daily.setInterval(kDayMs);
    connect(&m_daily, &QTimer::timeout, this, &OptionsAdapter::forgetOldSongs);
    m_daily.start();

    connect(&m_catalogue, &services::catalogue::Catalogue::stationsChanged, this, &Options::stationListChanged);
    connect(&m_catalogue, &services::catalogue::Catalogue::ready, this, &Options::stationListChanged);
    connect(&m_catalogue, &services::catalogue::Catalogue::refreshStarted, this, [this] {
        m_failed = false;
        m_readSoFar = 0;
        Q_EMIT stationListChanged();
    });
    connect(&m_catalogue, &services::catalogue::Catalogue::refreshProgress, this, [this](int soFar) {
        m_readSoFar = soFar;
        Q_EMIT stationListChanged();
    });
    connect(&m_catalogue, &services::catalogue::Catalogue::refreshFinished, this, [this](bool ok) {
        m_failed = !ok;
        m_readSoFar = 0;
        Q_EMIT stationListChanged();
        // Said only for Update now, so the listener knows the wait is over; the daily update in
        // the background says nothing.
        if (std::exchange(m_updateAsked, false) && ok) {
            Q_EMIT stationListUpdated(stationList().stations);
        }
    });
    connect(&m_catalogue, &services::catalogue::Catalogue::hiddenChanged, this, &Options::hiddenStationsChanged);
    connect(&m_player, &services::Player::audioDevicesChanged, this, &Options::audioOutputsChanged);
}

OptionsAdapter::~OptionsAdapter() = default;

QStringView OptionsAdapter::keyOf(Option option)
{
    switch (option) {
    case Option::PlayLastStation:
        return keys::kPlayLastStation;
    case Option::StartAtHalfVolume:
        return keys::kStartVolume;
    case Option::AudioDevice:
        return keys::kAudioDevice;
    case Option::LoudnessLevelling:
        return keys::kLoudnessLevelling;
    case Option::FadeBetweenStations:
        return keys::kFadeBetweenStations;
    case Option::Buffer:
        return keys::kBuffer;
    case Option::LightStream:
        return keys::kPreferLightStream;
    case Option::RecordingFolder:
        return keys::kRecordingFolder;
    case Option::RecordingPerSong:
        return keys::kRecordingPerSong;
    case Option::RecordingNamePattern:
        return keys::kRecordingNamePattern;
    case Option::RecordingKeepMargin:
        return keys::kRecordingKeepMargin;
    case Option::RecordingSkipIncomplete:
        return keys::kRecordingSkipIncomplete;
    case Option::DailyUpdate:
        return keys::kDailyUpdate;
    case Option::HomeCountry:
        return keys::kHomeCountry;
    case Option::HideDead:
        return keys::kHideDead;
    case Option::OnePerStation:
        return keys::kOnePerStation;
    case Option::SearchOnline:
        return keys::kSearchOnline;
    case Option::ReportPlays:
        return keys::kReportPlays;
    case Option::SongCovers:
        return keys::kSongCovers;
    case Option::KeepSongsDays:
        return keys::kKeepSongsDays;
    case Option::CloseToTray:
        return keys::kCloseToTray;
    case Option::CloseNoteOff:
        return keys::kCloseNoteOff;
    case Option::StartWithComputer:
        return keys::kStartWithComputer;
    case Option::StartInTray:
        return keys::kStartInTray;
    case Option::NotifySong:
        return keys::kNotifySong;
    case Option::NotifyRecording:
        return keys::kNotifyRecording;
    case Option::WelcomeDone:
        return keys::kWelcomeDone;
    case Option::Tastes:
        return keys::kTastes;
    case Option::Accent:
        return keys::kAccent;
    case Option::CoverColours:
        return keys::kCoverColours;
    case Option::CoverAccent:
        return keys::kCoverAccent;
    }
    return {};
}

QVariant OptionsAdapter::value(Option option) const
{
    const core::Settings& s = m_settings;
    switch (option) {
    case Option::PlayLastStation:
        return s.playLastStation();
    case Option::StartAtHalfVolume:
        return s.startAtHalfVolume();
    case Option::AudioDevice:
        return s.audioDevice();
    case Option::LoudnessLevelling:
        return s.loudnessLevelling();
    case Option::FadeBetweenStations:
        return s.fadeBetweenStations();
    case Option::Buffer:
        return static_cast<int>(s.buffer());
    case Option::LightStream:
        return s.preferLightStream();
    case Option::RecordingFolder:
        return s.recordingFolder();
    case Option::RecordingPerSong:
        return s.recordingPerSong();
    case Option::RecordingNamePattern:
        return s.recordingNamePattern();
    case Option::RecordingKeepMargin:
        return s.recordingKeepMargin();
    case Option::RecordingSkipIncomplete:
        return s.recordingSkipIncomplete();
    case Option::DailyUpdate:
        return s.dailyUpdate();
    case Option::HomeCountry:
        return s.homeCountry();
    case Option::HideDead:
        return s.hideDead();
    case Option::OnePerStation:
        return s.onePerStation();
    case Option::SearchOnline:
        return s.searchOnline();
    case Option::ReportPlays:
        return s.reportPlays();
    case Option::SongCovers:
        return s.songCovers();
    case Option::KeepSongsDays:
        return s.keepSongsDays();
    case Option::CloseToTray:
        return s.closeToTray();
    case Option::CloseNoteOff:
        return s.closeNoteOff();
    case Option::StartWithComputer:
        return s.startWithComputer();
    case Option::StartInTray:
        return s.startInTray();
    case Option::NotifySong:
        return s.notifySong();
    case Option::NotifyRecording:
        return s.notifyRecording();
    case Option::WelcomeDone:
        return s.welcomeDone();
    case Option::Tastes:
        return s.tastes();
    case Option::Accent:
        return s.accent();
    case Option::CoverColours:
        return s.coverColours();
    case Option::CoverAccent:
        return s.coverAccent();
    }
    return {};
}

void OptionsAdapter::setValue(Option option, const QVariant& value)
{
    core::Settings& s = m_settings;
    switch (option) {
    case Option::PlayLastStation:
        s.setPlayLastStation(value.toBool());
        break;
    case Option::StartAtHalfVolume:
        s.setStartAtHalfVolume(value.toBool());
        break;
    case Option::AudioDevice:
        s.setAudioDevice(value.toString());
        break;
    case Option::LoudnessLevelling:
        s.setLoudnessLevelling(value.toBool());
        break;
    case Option::FadeBetweenStations:
        s.setFadeBetweenStations(value.toBool());
        break;
    case Option::Buffer:
        s.setBuffer(static_cast<core::Settings::Buffer>(std::clamp(value.toInt(), 0, 2)));
        break;
    case Option::LightStream:
        s.setPreferLightStream(value.toBool());
        break;
    case Option::RecordingFolder:
        s.setRecordingFolder(value.toString());
        break;
    case Option::RecordingPerSong:
        s.setRecordingPerSong(value.toBool());
        break;
    case Option::RecordingNamePattern:
        s.setRecordingNamePattern(value.toString());
        break;
    case Option::RecordingKeepMargin:
        s.setRecordingKeepMargin(value.toBool());
        break;
    case Option::RecordingSkipIncomplete:
        s.setRecordingSkipIncomplete(value.toBool());
        break;
    case Option::DailyUpdate:
        s.setDailyUpdate(value.toBool());
        break;
    case Option::HomeCountry:
        s.setHomeCountry(value.toString());
        break;
    case Option::HideDead:
        s.setHideDead(value.toBool());
        break;
    case Option::OnePerStation:
        s.setOnePerStation(value.toBool());
        break;
    case Option::SearchOnline:
        s.setSearchOnline(value.toBool());
        break;
    case Option::ReportPlays:
        s.setReportPlays(value.toBool());
        break;
    case Option::SongCovers:
        s.setSongCovers(value.toBool());
        break;
    case Option::KeepSongsDays:
        s.setKeepSongsDays(value.toInt());
        break;
    case Option::CloseToTray:
        s.setCloseToTray(value.toBool());
        break;
    case Option::CloseNoteOff:
        s.setCloseNoteOff(value.toBool());
        break;
    case Option::StartWithComputer:
        s.setStartWithComputer(value.toBool());
        break;
    case Option::StartInTray:
        s.setStartInTray(value.toBool());
        break;
    case Option::NotifySong:
        s.setNotifySong(value.toBool());
        break;
    case Option::NotifyRecording:
        s.setNotifyRecording(value.toBool());
        break;
    case Option::WelcomeDone:
        s.setWelcomeDone(value.toBool());
        break;
    case Option::Tastes:
        s.setTastes(value.toStringList());
        break;
    case Option::Accent:
        s.setAccent(value.toString());
        break;
    case Option::CoverColours:
        s.setCoverColours(value.toBool());
        break;
    case Option::CoverAccent:
        s.setCoverAccent(value.toBool());
        break;
    }
}

void OptionsAdapter::apply(Option option)
{
    switch (option) {
    case Option::DailyUpdate:
        m_catalogue.setAutoRefresh(m_settings.dailyUpdate());
        break;
    case Option::HomeCountry: {
        const QString code = m_settings.homeCountry();
        m_stations.setHomeCountryCode(code.isEmpty() ? desktopCountry() : code);
        break;
    }
    case Option::HideDead:
    case Option::OnePerStation:
        m_stations.setShownRules(m_settings.hideDead(), m_settings.onePerStation());
        break;
    case Option::SearchOnline:
        m_catalogue.setSearchOnline(m_settings.searchOnline());
        break;
    case Option::ReportPlays:
        m_catalogue.setReportPlays(m_settings.reportPlays());
        break;
    case Option::Tastes:
        m_stations.setTastes(m_settings.tastes());
        break;
    case Option::KeepSongsDays:
        forgetOldSongs();
        break;
    case Option::SongCovers:
        // Off: the songs waiting for a cover are not asked about.
        if (!m_settings.songCovers()) {
            m_artwork.cancelAll();
        }
        break;
    case Option::StartWithComputer: {
        if (m_puttingBack) {
            break;
        }
        const bool on = m_settings.startWithComputer();
        if (!platform::Autostart::set(on, this, [this] { putBackStartWithComputer(); })) {
            qWarning("Radiobox could not change starting with the computer");
            if (on) {
                putBackStartWithComputer();
            }
        }
        break;
    }
    default:
        // The player and the recorder read the rest themselves, when they change or as they act.
        break;
    }
}

void OptionsAdapter::putBackStartWithComputer()
{
    // Turned off again without asking the desktop a second time: nothing was set.
    m_puttingBack = true;
    m_settings.setStartWithComputer(false);
    m_puttingBack = false;
    Q_EMIT problem(tr("The desktop did not allow Radiobox to start with the computer, so it is off again."));
}

void OptionsAdapter::forgetOldSongs()
{
    m_history.forgetSongsBefore(QDateTime::currentDateTime().addDays(-m_settings.keepSongsDays()));
}

ui::model::StationListInfo OptionsAdapter::stationList() const
{
    ui::model::StationListInfo info;
    if (m_catalogue.isReady()) {
        info.stations = m_catalogue.reader().stationCount();
        info.updatedAt = m_catalogue.refreshedAt().toLocalTime();
    }
    info.updating = m_catalogue.isRefreshing();
    info.failed = m_failed;
    info.readSoFar = m_readSoFar;
    return info;
}

void OptionsAdapter::updateStationList()
{
    m_updateAsked = true;
    m_catalogue.refreshNow();
}

QList<ui::model::AudioOutput> OptionsAdapter::audioOutputs() const
{
    QList<ui::model::AudioOutput> out;
    for (const services::Player::AudioDevice& device : m_player.audioDevices()) {
        if (device.name != u"auto") {
            out << ui::model::AudioOutput{.name = device.name, .description = device.description};
        }
    }
    return out;
}

QList<ui::model::HiddenStation> OptionsAdapter::hiddenStations() const
{
    QList<ui::model::HiddenStation> out;
    if (!m_catalogue.isReady()) {
        return out;
    }
    for (const services::catalogue::HiddenStation& h : m_catalogue.reader().hidden()) {
        out << ui::model::HiddenStation{.id = h.uuid, .name = h.name, .hiddenAt = h.hiddenAt.toLocalTime()};
    }
    return out;
}

void OptionsAdapter::showStation(const QString& id)
{
    m_catalogue.showStation(id);
}

QString OptionsAdapter::defaultRecordingFolder() const
{
    // The folder recordingFolder() falls back to when none was chosen.
    return QDir(QStandardPaths::writableLocation(QStandardPaths::MusicLocation)).filePath(u"Radiobox"_s);
}

QString OptionsAdapter::desktopCountry() const
{
    return QLocale::territoryToCode(QLocale::system().territory());
}

} // namespace radiobox::app
