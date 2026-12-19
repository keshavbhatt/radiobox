#include "services/player/alarm_clock.h"

#include "services/player/player.h"
#include "services/player/player_logging.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimeZone>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace radiobird::services {

namespace {

constexpr int kJsonVersion = 1;
constexpr int kCheckMs = 5000;

} // namespace

void Alarm::setRingsOn(Qt::DayOfWeek day, bool on)
{
    const auto bit = quint8(1U << (int(day) - 1));
    days = on ? quint8(days | bit) : quint8(days & ~bit);
}

QDateTime Alarm::nextAfter(const QDateTime& after) const
{
    if (!enabled || days == 0 || !time.isValid() || !after.isValid()) {
        return {};
    }
    // Eight days: today's time may already be past, and the same weekday comes round again.
    for (int offset = 0; offset <= 7; ++offset) {
        const QDate date = after.date().addDays(offset);
        if (!ringsOn(Qt::DayOfWeek(date.dayOfWeek()))) {
            continue;
        }
        const QDateTime candidate(date, time, after.timeRepresentation(),
                                  QDateTime::TransitionResolution::RelativeToBefore);
        if (candidate.isValid() && candidate > after) {
            return candidate;
        }
    }
    return {};
}

QByteArray Alarm::toJson() const
{
    QJsonArray list;
    for (int day = 1; day <= 7; ++day) {
        if (ringsOn(Qt::DayOfWeek(day))) {
            list.append(day);
        }
    }
    const QJsonObject root{
        {u"version"_s, kJsonVersion},
        {u"enabled"_s, enabled},
        {u"time"_s, time.toString(u"HH:mm"_s)},
        {u"days"_s, list},
        {u"stationId"_s, stationId},
        {u"stationName"_s, stationName},
        {u"volume"_s, volume},
        {u"rampUp"_s, rampUp},
    };
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

std::optional<Alarm> Alarm::fromJson(const QByteArray& json)
{
    QJsonParseError error{};
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject()) {
        return std::nullopt;
    }
    const QJsonObject root = document.object();
    Alarm alarm;
    alarm.enabled = root.value(u"enabled").toBool(false);
    const QTime time = QTime::fromString(root.value(u"time").toString(), u"HH:mm"_s);
    if (time.isValid()) {
        alarm.time = time;
    }
    if (root.contains(u"days")) {
        alarm.days = 0;
        for (const QJsonValue& day : root.value(u"days").toArray()) {
            const int number = day.toInt();
            if (number >= 1 && number <= 7) {
                alarm.setRingsOn(Qt::DayOfWeek(number), true);
            }
        }
    }
    alarm.stationId = root.value(u"stationId").toString();
    alarm.stationName = root.value(u"stationName").toString();
    alarm.volume = std::clamp(root.value(u"volume").toInt(alarm.volume), 0, 100);
    alarm.rampUp = root.value(u"rampUp").toBool(true);
    return alarm;
}

AlarmClock::AlarmClock(QObject* parent, Clock clock)
    : QObject(parent)
    , m_clock(clock ? std::move(clock) : Clock([] { return QDateTime::currentDateTime(); }))
{
    qRegisterMetaType<Alarm>();
    m_timer.setInterval(kCheckMs);
    m_timer.setTimerType(Qt::VeryCoarseTimer);
    connect(&m_timer, &QTimer::timeout, this, &AlarmClock::check);
}

AlarmClock::~AlarmClock() = default;

void AlarmClock::setAlarm(const Alarm& alarm)
{
    const bool same = alarm == m_alarm;
    m_alarm = alarm;
    if (!same) {
        Q_EMIT alarmChanged(m_alarm);
    }
    schedule(m_clock());
}

void AlarmClock::schedule(const QDateTime& after)
{
    const QDateTime next = m_alarm.nextAfter(after);
    if (next.isValid()) {
        m_timer.start();
    } else {
        m_timer.stop();
    }
    if (next != m_next) {
        m_next = next;
        qCInfo(lcTimers) << "alarm next rings" << next;
        Q_EMIT nextRingChanged(next);
    }
}

void AlarmClock::check()
{
    if (!m_next.isValid()) {
        return;
    }
    const QDateTime now = m_clock();
    if (now < m_next) {
        return;
    }
    const QDateTime due = m_next;
    schedule(now);
    if (due.secsTo(now) <= qint64(kGraceMinutes) * 60) {
        qCInfo(lcTimers) << "alarm rings for" << m_alarm.stationName;
        Q_EMIT ring(m_alarm);
    } else {
        qCInfo(lcTimers) << "alarm missed at" << due;
        Q_EMIT missed(m_alarm, due);
    }
}

void AlarmClock::wake(Player* player, const Station& station, const Alarm& alarm)
{
    player->setVolume(alarm.volume);
    if (alarm.rampUp) {
        // The minute of getting louder starts with the first sound, not with connecting.
        player->setFade(0.0);
        auto* const once = new QObject(player);
        QObject::connect(player, &Player::firstSound, once, [player, once] {
            once->deleteLater();
            player->fadeTo(1.0, kRampMs);
        });
        player->play(station);
    } else {
        player->setFade(1.0);
        player->play(station);
    }
}

} // namespace radiobird::services
