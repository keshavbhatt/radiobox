#include "services/player/alarm_clock.h"
#include "services/player/sleep_timer.h"

#include <QSignalSpy>
#include <QTest>
#include <QTimeZone>

using namespace Qt::StringLiterals;
using namespace radiobird::services;

namespace {

constexpr qint64 kMinute = 60 * 1000;

QDateTime at(const char* text, const QTimeZone& zone)
{
    const QDateTime local = QDateTime::fromString(QString::fromLatin1(text), u"yyyy-MM-dd HH:mm"_s);
    return QDateTime(local.date(), local.time(), zone);
}

} // namespace

/// The sleep timer on a clock the test moves, and the alarm's arithmetic over days and clock
/// changes.
class TestPlayerTimers : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void sleepTimerCountsDownAndFades()
    {
        qint64 now = 1'000'000;
        SleepTimer timer(nullptr, [&now] { return now; });
        QSignalSpy expired(&timer, &SleepTimer::expired);
        QSignalSpy fades(&timer, &SleepTimer::fadeChanged);
        timer.start(30);
        QCOMPARE(timer.mode(), SleepTimer::Mode::Minutes);
        QCOMPARE(timer.remainingSeconds(), 30 * 60);

        now += 28 * kMinute;
        timer.tick();
        QCOMPARE(timer.remainingSeconds(), 2 * 60);
        QCOMPARE(timer.fadeFactor(), 1.0);

        // The last minute fades: half way through it, half volume.
        now += kMinute + 30 * 1000;
        timer.tick();
        QCOMPARE(timer.remainingSeconds(), 30);
        QCOMPARE(timer.fadeFactor(), 0.5);
        QVERIFY(expired.isEmpty());

        now += 30 * 1000;
        timer.tick();
        QCOMPARE(expired.count(), 1);
        QCOMPARE(timer.mode(), SleepTimer::Mode::Off);
        // At the end the fade went to 0, then back to 1 for the next start.
        QCOMPARE(fades.at(fades.count() - 2).first().toDouble(), 0.0);
        QCOMPARE(timer.fadeFactor(), 1.0);
    }

    void sleepTimerAfterTheComputerSlept()
    {
        qint64 now = 0;
        SleepTimer timer(nullptr, [&now] { return now; });
        QSignalSpy expired(&timer, &SleepTimer::expired);
        timer.start(15);
        // No ticks while asleep; the first tick after waking ends it.
        now += 3 * 60 * kMinute;
        timer.tick();
        QCOMPARE(expired.count(), 1);
    }

    void sleepTimerCancelled()
    {
        qint64 now = 0;
        SleepTimer timer(nullptr, [&now] { return now; });
        QSignalSpy expired(&timer, &SleepTimer::expired);
        timer.start(1);
        now += 45 * 1000;
        timer.tick();
        QVERIFY(timer.fadeFactor() < 1.0);
        timer.cancel();
        QCOMPARE(timer.fadeFactor(), 1.0);
        now += kMinute;
        timer.tick();
        QVERIFY(expired.isEmpty());
        QCOMPARE(timer.remainingSeconds(), 0);
    }

    void sleepTimerEndOfSong()
    {
        qint64 now = 0;
        SleepTimer timer(nullptr, [&now] { return now; });
        QSignalSpy expired(&timer, &SleepTimer::expired);
        timer.startEndOfSong();
        now += 10 * kMinute;
        timer.tick();
        QVERIFY(expired.isEmpty());
        QCOMPARE(timer.fadeFactor(), 1.0);

        timer.songChanged();
        now += SleepTimer::kSongFadeSeconds * 500;
        timer.tick();
        QCOMPARE(timer.fadeFactor(), 0.5);
        now += SleepTimer::kSongFadeSeconds * 500;
        timer.tick();
        QCOMPARE(expired.count(), 1);

        // A station that never changes its title still stops at the limit.
        timer.startEndOfSong();
        now += SleepTimer::kSongLimitMinutes * kMinute;
        timer.tick();
        QCOMPARE(expired.count(), 2);
    }

    void alarmNextRing_data()
    {
        QTest::addColumn<QString>("after");
        QTest::addColumn<QString>("time");
        QTest::addColumn<QList<int>>("days");
        QTest::addColumn<QString>("expected");

        // 2026-12-19 is a Saturday.
        QTest::newRow("later today") << u"2026-12-19 05:00"_s << u"06:30"_s << QList<int>{6} << u"2026-12-19 06:30"_s;
        QTest::newRow("today has passed") << u"2026-12-19 07:00"_s << u"06:30"_s << QList<int>{6}
                                          << u"2026-12-26 06:30"_s;
        QTest::newRow("exactly now rings next time") << u"2026-12-19 06:30"_s << u"06:30"_s << QList<int>{6, 7}
                                                     << u"2026-12-20 06:30"_s;
        QTest::newRow("weekdays from saturday") << u"2026-12-19 07:00"_s << u"06:30"_s
                                                << QList<int>{1, 2, 3, 4, 5} << u"2026-12-21 06:30"_s;
        QTest::newRow("over the year end") << u"2026-12-31 23:59"_s << u"00:00"_s << QList<int>{5}
                                           << u"2027-01-01 00:00"_s;
        QTest::newRow("over a leap day") << u"2028-02-28 08:00"_s << u"07:00"_s << QList<int>{2}
                                         << u"2028-02-29 07:00"_s;
    }

    void alarmNextRing()
    {
        QFETCH(QString, after);
        QFETCH(QString, time);
        QFETCH(QList<int>, days);
        QFETCH(QString, expected);
        const QTimeZone berlin("Europe/Berlin");
        QVERIFY(berlin.isValid());
        Alarm alarm;
        alarm.enabled = true;
        alarm.time = QTime::fromString(time, u"HH:mm"_s);
        alarm.days = 0;
        for (const int day : days) {
            alarm.setRingsOn(Qt::DayOfWeek(day), true);
        }
        const QDateTime next = alarm.nextAfter(at(after.toLatin1().constData(), berlin));
        QCOMPARE(next.toString(u"yyyy-MM-dd HH:mm"_s), expected);
    }

    void alarmAcrossClockChanges()
    {
        const QTimeZone berlin("Europe/Berlin");
        Alarm alarm;
        alarm.enabled = true;
        alarm.days = 0x7F;

        // 2026-03-29: 02:00 jumps to 03:00. 02:30 does not exist that night: it rings at 03:30,
        // one hour after 01:30, as it would have without the change.
        alarm.time = QTime(2, 30);
        QDateTime next = alarm.nextAfter(at("2026-03-29 00:00", berlin));
        QCOMPARE(next.date(), QDate(2026, 3, 29));
        QCOMPARE(next.time(), QTime(3, 30));
        QCOMPARE(next.toUTC().time(), QTime(1, 30));

        // An ordinary time on that day is as asked, in summer time.
        alarm.time = QTime(6, 30);
        next = alarm.nextAfter(at("2026-03-29 00:00", berlin));
        QCOMPARE(next.time(), QTime(6, 30));
        QCOMPARE(next.offsetFromUtc(), 2 * 3600);
        // From the night before, the 24 hours between alarms are 23 real hours.
        const QDateTime before = alarm.nextAfter(at("2026-03-28 00:00", berlin));
        QCOMPARE(before.secsTo(next), 23 * 3600);

        // 2026-10-25: 03:00 goes back to 02:00, so 02:30 happens twice: it rings once.
        alarm.time = QTime(2, 30);
        const QDateTime first = alarm.nextAfter(at("2026-10-25 00:00", berlin));
        QCOMPARE(first.time(), QTime(2, 30));
        QCOMPARE(first.offsetFromUtc(), 2 * 3600);
        const QDateTime again = alarm.nextAfter(first);
        QCOMPARE(again.date(), QDate(2026, 10, 26));
    }

    void alarmOffOrNoDays()
    {
        Alarm alarm;
        QVERIFY(!alarm.nextAfter(QDateTime::currentDateTime()).isValid());
        alarm.enabled = true;
        alarm.days = 0;
        QVERIFY(!alarm.nextAfter(QDateTime::currentDateTime()).isValid());
    }

    void alarmJson()
    {
        Alarm alarm;
        alarm.enabled = true;
        alarm.time = QTime(6, 5);
        alarm.days = 0;
        alarm.setRingsOn(Qt::Saturday, true);
        alarm.setRingsOn(Qt::Monday, true);
        alarm.stationId = u"abc"_s;
        alarm.stationName = u"Sunrise Bhakti"_s;
        alarm.volume = 30;
        alarm.rampUp = false;
        const QByteArray json = alarm.toJson();
        QVERIFY(json.contains(R"("time":"06:05")"));
        QVERIFY(json.contains(R"("days":[1,6])"));
        const std::optional<Alarm> back = Alarm::fromJson(json);
        QVERIFY(back.has_value());
        QCOMPARE(back->toJson(), json);
        QVERIFY(*back == alarm);
        QVERIFY(!Alarm::fromJson("nonsense").has_value());
        // Defaults fill what is missing.
        const std::optional<Alarm> bare = Alarm::fromJson("{}");
        QVERIFY(bare.has_value());
        QCOMPARE(bare->time, QTime(6, 30));
        QCOMPARE(bare->days, quint8(0x1F));
        QVERIFY(!bare->enabled);
    }

    void alarmClockRingsAndMisses()
    {
        const QTimeZone berlin("Europe/Berlin");
        QDateTime now = at("2026-12-21 06:00", berlin);
        AlarmClock clock(nullptr, [&now] { return now; });
        QSignalSpy ring(&clock, &AlarmClock::ring);
        QSignalSpy missed(&clock, &AlarmClock::missed);
        Alarm alarm;
        alarm.enabled = true;
        alarm.time = QTime(6, 30);
        clock.setAlarm(alarm);
        QCOMPARE(clock.nextRing(), at("2026-12-21 06:30", berlin));
        // Half an hour ahead: the clock is read once a minute, not every few seconds.
        QCOMPARE(clock.checkInMs(), 60 * 1000);

        now = at("2026-12-21 06:29", berlin).addSecs(30);
        clock.check();
        QVERIFY(ring.isEmpty());
        // Half a minute ahead: read again when it is due.
        QCOMPARE(clock.checkInMs(), 30 * 1000);
        // Woken from sleep two minutes late: still rings.
        now = at("2026-12-21 06:32", berlin);
        clock.check();
        QCOMPARE(ring.count(), 1);
        QCOMPARE(clock.nextRing(), at("2026-12-22 06:30", berlin));

        // Asleep until 08:00 the next day: missed, and set for the day after.
        now = at("2026-12-22 08:00", berlin);
        clock.check();
        QCOMPARE(ring.count(), 1);
        QCOMPARE(missed.count(), 1);
        QCOMPARE(missed.first().at(1).toDateTime(), at("2026-12-22 06:30", berlin));
        QCOMPARE(clock.nextRing(), at("2026-12-23 06:30", berlin));

        alarm.enabled = false;
        clock.setAlarm(alarm);
        QVERIFY(!clock.nextRing().isValid());
        QCOMPARE(clock.checkInMs(), -1);
    }

    // The wait follows the alarm's clock, not the computer's: the same at any time of day, over
    // midnight, and over the hour that a change to or from summer time adds or takes away.
    void alarmClockWaitsOverMidnightAndTimeChanges()
    {
        const QTimeZone berlin("Europe/Berlin");
        QVERIFY(berlin.isValid());
        QDateTime now;
        AlarmClock clock(nullptr, [&now] { return now; });
        QSignalSpy ring(&clock, &AlarmClock::ring);
        Alarm alarm;
        alarm.enabled = true;
        alarm.days = 0x7F;

        // Just before midnight, for an alarm just after it.
        now = at("2026-12-31 23:59", berlin).addSecs(50);
        alarm.time = QTime(0, 0, 20);
        clock.setAlarm(alarm);
        QCOMPARE(clock.nextRing(), QDateTime(QDate(2027, 1, 1), QTime(0, 0, 20), berlin));
        QCOMPARE(clock.checkInMs(), 30 * 1000);
        now = now.addSecs(30);
        clock.check();
        QCOMPARE(ring.count(), 1);
        QCOMPARE(clock.nextRing(), QDateTime(QDate(2027, 1, 2), QTime(0, 0, 20), berlin));
        QCOMPARE(clock.checkInMs(), 60 * 1000);

        // Spring: 02:00 is 03:00. Half a minute before 02:00 an alarm at 03:00 is half a minute away.
        now = at("2027-03-28 01:59", berlin).addSecs(30);
        alarm.time = QTime(3, 0);
        clock.setAlarm(alarm);
        QCOMPARE(clock.checkInMs(), 30 * 1000);
        now = now.addSecs(30);
        clock.check();
        QCOMPARE(ring.count(), 2);

        // Autumn: 03:00 summer time is 02:00 again. A minute before, the alarm at 03:00 is an hour
        // and a minute away, so the clock is read each minute until then, and it rings once.
        now = QDateTime(QDate(2027, 10, 31), QTime(2, 59), berlin, QDateTime::TransitionResolution::PreferBefore);
        QVERIFY(now.isDaylightTime());
        clock.setAlarm(alarm);
        QCOMPARE(clock.nextRing().secsTo(now), -61 * 60);
        QCOMPARE(clock.checkInMs(), 60 * 1000);
        for (int minute = 1; minute <= 61; ++minute) {
            now = now.addSecs(60);
            clock.check();
        }
        QCOMPARE(ring.count(), 3);
        QCOMPARE(clock.nextRing(), at("2027-11-01 03:00", berlin));
    }
};

QTEST_GUILESS_MAIN(TestPlayerTimers)
#include "tst_player_timers.moc"
