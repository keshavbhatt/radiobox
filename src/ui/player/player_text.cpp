#include "ui/player/player_text.h"

#include "ui/parts/text_lines.h"

#include <QCoreApplication>
#include <QTimeZone>
#include <QStringList>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace radiobox::ui::player {

namespace {

constexpr int kSecondsInMinute = 60;
constexpr int kMinutesInHour = 60;
constexpr int kSecondsInHour = 3600;
constexpr int kDaysInWeek = 7;
constexpr int kThousand = 1000;
constexpr quint8 kWeekdays = 0x1F;
constexpr quint8 kWeekends = 0x60;
constexpr quint8 kEveryDay = 0x7F;

QString tr(const char* text, const char* disambiguation = nullptr, int n = -1)
{
    return QCoreApplication::translate("radiobox::ui::player", text, disambiguation, n);
}

QString dayName(int isoDay)
{
    static const std::array<const char*, kDaysInWeek> kNames{
        QT_TRANSLATE_NOOP("radiobox::ui::player", "Monday"),   QT_TRANSLATE_NOOP("radiobox::ui::player", "Tuesday"),
        QT_TRANSLATE_NOOP("radiobox::ui::player", "Wednesday"), QT_TRANSLATE_NOOP("radiobox::ui::player", "Thursday"),
        QT_TRANSLATE_NOOP("radiobox::ui::player", "Friday"),   QT_TRANSLATE_NOOP("radiobox::ui::player", "Saturday"),
        QT_TRANSLATE_NOOP("radiobox::ui::player", "Sunday")};
    return tr(kNames.at(static_cast<size_t>(isoDay - 1)));
}

} // namespace

QString notAnsweringText(model::PlayingState::Why why)
{
    switch (why) {
    case model::PlayingState::Why::Refused:
        return tr("This station refused the connection.");
    case model::PlayingState::Why::Gone:
        return tr("This station's address no longer works.");
    case model::PlayingState::Why::NoSound:
        return tr("This station's address gives no sound.");
    case model::PlayingState::Why::NoAnswer:
        break;
    }
    return tr("This station is not answering.");
}

QString alarmMissedText(const QDateTime& when)
{
    return tr("The %1 alarm did not ring: the computer was asleep.").arg(timeText(when.time()));
}

QString alarmRangText(const QTime& time, const QString& station, bool rampUp)
{
    return rampUp ? tr("The %1 alarm rang: %2, getting louder over a minute.").arg(timeText(time), station)
                  : tr("The %1 alarm rang: %2.").arg(timeText(time), station);
}

QString clockText(int seconds)
{
    seconds = std::max(0, seconds);
    const int h = seconds / kSecondsInHour;
    const int m = (seconds % kSecondsInHour) / kSecondsInMinute;
    const int s = seconds % kSecondsInMinute;
    const QString ms = u"%1:%2"_s.arg(m, 2, 10, QChar(u'0')).arg(s, 2, 10, QChar(u'0'));
    return h > 0 ? u"%1:%2"_s.arg(h).arg(ms) : ms;
}

QString minutesText(int minutes)
{
    if (minutes >= kMinutesInHour && minutes % kMinutesInHour == 0) {
        return tr("%n hour(s)", nullptr, minutes / kMinutesInHour);
    }
    return tr("%n minute(s)", nullptr, minutes);
}

QString sleepTip(int seconds)
{
    const int minutes = std::max(0, seconds) / kSecondsInMinute;
    return tr("Sleep timer: stops in %n minute(s). Click to change or turn it off", nullptr, minutes);
}

QString daysText(quint8 days)
{
    days &= kEveryDay;
    if (days == kEveryDay) {
        return tr("every day");
    }
    if (days == kWeekdays) {
        return tr("weekdays");
    }
    if (days == kWeekends) {
        return tr("weekends");
    }
    QStringList names;
    for (int day = 1; day <= kDaysInWeek; ++day) {
        if ((days & (1U << (day - 1))) != 0) {
            names << dayName(day);
        }
    }
    if (names.size() < 2) {
        return names.value(0);
    }
    const QString last = names.takeLast();
    return tr("%1 and %2").arg(names.join(u", "_s), last);
}

QString timeText(const QTime& time)
{
    return timeOfDay(time);
}

QString alarmMenuText(const model::AlarmState& alarm)
{
    return tr("Alarm %1, %2").arg(timeText(alarm.time), daysText(alarm.days));
}

QString alarmSetText(const model::AlarmState& alarm)
{
    const QString days = daysText(alarm.days);
    const QString when = (alarm.days & kEveryDay) == kEveryDay ? days : tr("on %1").arg(days);
    return tr("Alarm set: %1 at %2 %3.").arg(alarm.station.name, timeText(alarm.time), when);
}

QString bandText(int hertz)
{
    return hertz >= kThousand ? u"%1k"_s.arg(hertz / kThousand) : QString::number(hertz);
}

QString gainText(int db)
{
    return db > 0 ? u"+%1"_s.arg(db) : QString::number(db);
}

QDateTime nextRing(const model::AlarmState& alarm, const QDateTime& after)
{
    if (!alarm.enabled || (alarm.days & kEveryDay) == 0 || !alarm.time.isValid()) {
        return {};
    }
    for (int ahead = 0; ahead <= kDaysInWeek; ++ahead) {
        const QDate day = after.date().addDays(ahead);
        const QDateTime at(day, alarm.time, after.timeZone());
        if (at > after && alarm.ringsOn(day.dayOfWeek())) {
            return at;
        }
    }
    return {};
}

} // namespace radiobox::ui::player
