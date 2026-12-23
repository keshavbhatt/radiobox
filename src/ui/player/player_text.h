#pragma once

#include "ui/model/player_tools.h"
#include "ui/model/playing_state.h"

#include <QString>
#include <QTime>

/// The words the player's screens build from numbers: the timer's time left, the alarm's days.
namespace radiobox::ui::player {

/// What the bar and Now playing say when a station gives up: "This station is not answering.",
/// "This station refused the connection." and so on.
[[nodiscard]] QString notAnsweringText(model::PlayingState::Why why);
/// "24:10", "1:05:00".
[[nodiscard]] QString clockText(int seconds);
/// "15 minutes", "1 hour", "2 hours", "90 minutes".
[[nodiscard]] QString minutesText(int minutes);
/// The sleep timer button's tooltip: "Sleep timer: stops in 24 minutes. Click to change or turn
/// it off".
[[nodiscard]] QString sleepTip(int seconds);
/// "weekdays", "weekends", "every day", "Monday", "Monday, Wednesday and Friday"; empty for none.
[[nodiscard]] QString daysText(quint8 days);
/// A time of day as the user's locale writes it: "6:30 am" or "06:30".
[[nodiscard]] QString timeText(const QTime& time);
/// The main menu's entry for a set alarm: "Alarm 06:30, weekdays".
[[nodiscard]] QString alarmMenuText(const model::AlarmState& alarm);
/// The toast after setting it: "Alarm set: Sunrise Bhakti at 06:30 on weekdays."
[[nodiscard]] QString alarmSetText(const model::AlarmState& alarm);
/// The toast when the computer slept through the alarm: "The 06:30 alarm did not ring: the
/// computer was asleep."
[[nodiscard]] QString alarmMissedText(const QDateTime& when);
/// "The 06:30 alarm rang: Sunrise Bhakti, getting louder over a minute."
[[nodiscard]] QString alarmRangText(const QTime& time, const QString& station, bool rampUp);
/// The band's label under its slider: "32", "1k", "16k".
[[nodiscard]] QString bandText(int hertz);
/// A gain as the band shows it over its slider: "+3", "0", "-1".
[[nodiscard]] QString gainText(int db);
/// The first time after `after` the alarm rings; invalid when it is off or has no day.
[[nodiscard]] QDateTime nextRing(const model::AlarmState& alarm, const QDateTime& after);

} // namespace radiobox::ui::player
