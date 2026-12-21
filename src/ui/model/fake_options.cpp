#include "ui/model/fake_options.h"

#include <QTimer>

using namespace Qt::StringLiterals;

namespace radiobox::ui::model {

namespace {

constexpr int kStations = 64330;
constexpr int kUpdatedHour = 8;
constexpr int kUpdatedMinute = 10;
constexpr int kUpdateMs = 1500;

QDateTime todayAt(int hour, int minute)
{
    return QDateTime(QDate::currentDate(), QTime(hour, minute));
}

} // namespace

FakeOptions::FakeOptions(QObject* parent)
    : Options(parent)
    , m_values{{Option::PlayLastStation, false},
               {Option::StartAtHalfVolume, false},
               {Option::AudioDevice, u"auto"_s},
               {Option::LoudnessLevelling, true},
               {Option::FadeBetweenStations, true},
               {Option::Buffer, 1},
               {Option::LightStream, false},
               {Option::RecordingFolder, QString()},
               {Option::RecordingPerSong, true},
               {Option::RecordingNamePattern, u"{artist} - {title}"_s},
               {Option::RecordingKeepMargin, true},
               {Option::RecordingSkipIncomplete, true},
               {Option::DailyUpdate, true},
               {Option::HomeCountry, QString()},
               {Option::HideDead, true},
               {Option::OnePerStation, true},
               {Option::SearchOnline, true},
               {Option::ReportPlays, true},
               {Option::SongCovers, true},
               {Option::KeepSongsDays, 30},
               {Option::CloseToTray, true},
               {Option::CloseNoteOff, false},
               {Option::StartWithComputer, false},
               {Option::StartInTray, false},
               {Option::NotifySong, false},
               {Option::NotifyRecording, true},
               {Option::WelcomeDone, true},
               {Option::Tastes, QStringList()},
               {Option::Accent, u"robin"_s},
               {Option::CoverColours, false},
               {Option::CoverAccent, false}}
    , m_list{.stations = kStations, .updatedAt = todayAt(kUpdatedHour, kUpdatedMinute)}
    , m_hidden{{.id = u"hidden-1"_s, .name = u"Static Night"_s, .hiddenAt = todayAt(7, 0).addDays(-3)},
               {.id = u"hidden-2"_s, .name = u"Radio Ninety"_s, .hiddenAt = todayAt(7, 0).addDays(-9)}}
{}

FakeOptions::~FakeOptions() = default;

QVariant FakeOptions::value(Option option) const
{
    return m_values.value(option);
}

void FakeOptions::setValue(Option option, const QVariant& value)
{
    if (m_values.value(option) == value) {
        return;
    }
    m_values.insert(option, value);
    Q_EMIT changed(option);
}

void FakeOptions::updateStationList()
{
    if (m_list.updating) {
        return;
    }
    m_list.updating = true;
    m_list.failed = false;
    m_list.readSoFar = 23400;
    Q_EMIT stationListChanged();
    QTimer::singleShot(kUpdateMs, this, [this] {
        m_list.updating = false;
        m_list.readSoFar = 0;
        m_list.updatedAt = QDateTime::currentDateTime();
        Q_EMIT stationListChanged();
        Q_EMIT stationListUpdated(m_list.stations);
    });
}

void FakeOptions::setStationList(const StationListInfo& info)
{
    m_list = info;
    Q_EMIT stationListChanged();
}

QList<AudioOutput> FakeOptions::audioOutputs() const
{
    return {{u"pipewire/built-in"_s, u"Built-in speakers"_s}, {u"pipewire/usb"_s, u"USB headset"_s}};
}

void FakeOptions::showStation(const QString& id)
{
    m_hidden.removeIf([&id](const HiddenStation& h) { return h.id == id; });
    Q_EMIT hiddenStationsChanged();
}

QString FakeOptions::defaultRecordingFolder() const
{
    return u"/home/asha/Music/Radiobox"_s;
}

QString FakeOptions::desktopCountry() const
{
    return u"IN"_s;
}

} // namespace radiobox::ui::model
