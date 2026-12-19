#include "platform/wake_watcher.h"

#include "platform/platform_logging.h"

#include <QDateTime>
#include <QNetworkInformation>

#include <chrono>

#ifdef Q_OS_LINUX
#include <time.h>
#endif

#ifdef RADIOBIRD_HAVE_DBUS
#include <QDBusError>
#endif

using namespace Qt::StringLiterals;

namespace radiobird::platform {

namespace {

WakeWatcher::Clocks systemClocks()
{
#ifdef Q_OS_LINUX
    const auto read = [](clockid_t clock) {
        timespec now{};
        clock_gettime(clock, &now);
        return qint64(now.tv_sec) * 1000 + qint64(now.tv_nsec / 1000000);
    };
    return {.awake = read(CLOCK_MONOTONIC), .total = read(CLOCK_BOOTTIME)};
#else
    const auto steady = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch());
    return {.awake = qint64(steady.count()), .total = QDateTime::currentMSecsSinceEpoch()};
#endif
}

/// One wake seen two ways (the clocks and logind) within this time is one wake.
constexpr qint64 kSameWakeMs = 30000;

} // namespace

WakeWatcher::WakeWatcher(QObject* parent, ClockSource clocks)
    : QObject(parent)
    , m_clocks(clocks ? std::move(clocks) : ClockSource(systemClocks))
{
    m_check.setInterval(kCheckMs);
    m_check.setTimerType(Qt::VeryCoarseTimer);
    connect(&m_check, &QTimer::timeout, this, &WakeWatcher::checkClocks);
}

WakeWatcher::~WakeWatcher() = default;

void WakeWatcher::checkClocks()
{
    const Clocks now = m_clocks();
    const qint64 slept = (now.total - m_last.total) - (now.awake - m_last.awake);
    const bool first = m_last.awake == 0 && m_last.total == 0;
    m_last = now;
    if (!first && slept >= kSleptMs) {
        qCInfo(lcPlatform) << "the computer slept for" << slept / 1000 << "s";
        announceWake("clocks");
    }
}

void WakeWatcher::announceWake(const char* how)
{
    const qint64 now = m_clocks().awake;
    if (m_wokeAt >= 0 && now - m_wokeAt < kSameWakeMs) {
        qCDebug(lcPlatform) << "the same wake, seen by" << how;
        return;
    }
    m_wokeAt = now;
    Q_EMIT woke();
}

void WakeWatcher::start()
{
    m_started = true;
    setClocksWanted(m_clocksWanted);
    watchNetwork();
#ifdef RADIOBIRD_HAVE_DBUS
    watchSleep(QDBusConnection::systemBus());
#endif
}

void WakeWatcher::setClocksWanted(bool wanted)
{
    m_clocksWanted = wanted;
    if (!m_started || wanted == m_check.isActive()) {
        return;
    }
    if (wanted) {
        m_last = m_clocks();
        m_check.start();
    } else {
        m_check.stop();
    }
}

#ifdef RADIOBIRD_HAVE_DBUS
bool WakeWatcher::watchSleep(const QDBusConnection& bus)
{
    if (!bus.isConnected()) {
        qCDebug(lcPlatform) << "sleep not watched: no system bus";
        return false;
    }
    QDBusConnection connection = bus;
    const bool ok = connection.connect(u"org.freedesktop.login1"_s, u"/org/freedesktop/login1"_s,
                                       u"org.freedesktop.login1.Manager"_s, u"PrepareForSleep"_s, this,
                                       SLOT(onPrepareForSleep(bool)));
    if (!ok) {
        qCDebug(lcPlatform) << "sleep not watched:" << connection.lastError().message();
    }
    return ok;
}
#endif

bool WakeWatcher::watchNetwork()
{
    if (!QNetworkInformation::loadBackendByFeatures(QNetworkInformation::Feature::Reachability)) {
        qCDebug(lcPlatform) << "network not watched: no backend";
        return false;
    }
    QNetworkInformation* info = QNetworkInformation::instance();
    m_offline = info->reachability() == QNetworkInformation::Reachability::Disconnected;
    connect(info, &QNetworkInformation::reachabilityChanged, this,
            [this](QNetworkInformation::Reachability reachability) {
                const bool offline = reachability == QNetworkInformation::Reachability::Disconnected;
                if (m_offline && !offline) {
                    qCInfo(lcPlatform) << "the network is back";
                    Q_EMIT networkReturned();
                }
                m_offline = offline;
            });
    return true;
}

void WakeWatcher::onPrepareForSleep(bool sleeping)
{
    if (sleeping) {
        qCInfo(lcPlatform) << "the computer goes to sleep";
        Q_EMIT aboutToSleep();
    } else {
        qCInfo(lcPlatform) << "the computer woke";
        announceWake("logind");
    }
}

} // namespace radiobird::platform
