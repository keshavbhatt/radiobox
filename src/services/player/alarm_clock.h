#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QObject>
#include <QString>
#include <QTime>
#include <QTimer>

#include <functional>
#include <optional>

namespace radiobird::services {

class Player;
struct Station;

/// "Wake me with a station": a time, the days it rings on, the station and how loud.
///
/// Stored as one JSON object (Settings::alarm()):
///
///     {"version": 1, "enabled": true, "time": "06:30", "days": [1, 2, 3, 4, 5],
///      "stationId": "...", "stationName": "Sunrise Bhakti", "volume": 45, "rampUp": true}
///
/// "days" are ISO weekdays, 1 Monday to 7 Sunday.
struct Alarm
{
    bool enabled = false;
    QTime time{6, 30};
    /// Bit (day - 1) for each ISO weekday it rings on; Monday to Friday by default.
    quint8 days = 0x1F;
    QString stationId;
    QString stationName;
    /// The volume it plays at, 0 to 100.
    int volume = 45;
    /// Start quietly and get louder over a minute.
    bool rampUp = true;

    [[nodiscard]] bool ringsOn(Qt::DayOfWeek day) const { return (days & (1U << (int(day) - 1))) != 0; }
    void setRingsOn(Qt::DayOfWeek day, bool on);

    /// The first time strictly after `after` that the alarm rings, in after's time zone;
    /// invalid when it is off or has no day. A time skipped by a clock change rings as long
    /// after the change as it would have before it (02:30 on a night that jumps from 02:00 to
    /// 03:00 rings at 03:30); a time that happens twice rings the first time only.
    [[nodiscard]] QDateTime nextAfter(const QDateTime& after) const;

    [[nodiscard]] QByteArray toJson() const;
    [[nodiscard]] static std::optional<Alarm> fromJson(const QByteArray& json);
    friend bool operator==(const Alarm&, const Alarm&) = default;
};

/// Rings the alarm while the app runs. It looks at the wall clock when the alarm is due and at
/// least once a minute before (nothing wakes the app more often while it waits), so a
/// computer that wakes from sleep just after the time still rings (within kGraceMinutes);
/// later than that the alarm counts as missed. It cannot wake a sleeping or switched-off
/// computer, nor ring when the app is not running.
class AlarmClock : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(AlarmClock)

public:
    using Clock = std::function<QDateTime()>;
    static constexpr int kGraceMinutes = 10;
    /// The slow start's length.
    static constexpr int kRampMs = 60 * 1000;

    explicit AlarmClock(QObject* parent = nullptr, Clock clock = {});
    ~AlarmClock() override;

    [[nodiscard]] const Alarm& alarm() const { return m_alarm; }
    void setAlarm(const Alarm& alarm);
    /// When it rings next; invalid when off.
    [[nodiscard]] QDateTime nextRing() const { return m_next; }

    /// Plays the station the way the alarm asks: at its volume, from silence over a minute
    /// when rampUp is on.
    static void wake(Player* player, const Station& station, const Alarm& alarm);

    /// Reads the clock now (the internal timer calls it; tests call it after moving time).
    void check();
    /// The wait set, from the clock's time, until the clock is read again; -1 when no alarm is
    /// set. The wait asked for, not what is left of it: a coarse timer moves its end by up to 5%,
    /// and what is left depends on the real time of day.
    [[nodiscard]] int checkInMs() const { return m_timer.isActive() ? m_timer.interval() : -1; }

Q_SIGNALS:
    void alarmChanged(const radiobird::services::Alarm& alarm);
    void nextRingChanged(const QDateTime& when);
    /// Time to wake: play alarm.stationId (see wake()).
    void ring(const radiobird::services::Alarm& alarm);
    /// The computer was asleep or the app closed at `when`, by more than kGraceMinutes.
    void missed(const radiobird::services::Alarm& alarm, const QDateTime& when);

private:
    void schedule(const QDateTime& after);
    /// Reads the clock again when the alarm is due, or in a minute if that is sooner.
    void wait(const QDateTime& now);

    Clock m_clock;
    QTimer m_timer;
    Alarm m_alarm;
    QDateTime m_next;
};

} // namespace radiobird::services

Q_DECLARE_METATYPE(radiobird::services::Alarm)
