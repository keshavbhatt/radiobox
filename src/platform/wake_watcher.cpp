#include "platform/wake_watcher.h"

#include "platform/platform_logging.h"

#include <QNetworkInformation>

#ifdef RADIOBIRD_HAVE_DBUS
#include <QDBusError>
#endif

using namespace Qt::StringLiterals;

namespace radiobird::platform {

WakeWatcher::WakeWatcher(QObject* parent)
    : QObject(parent)
{}

WakeWatcher::~WakeWatcher() = default;

bool WakeWatcher::start()
{
    bool any = watchNetwork();
#ifdef RADIOBIRD_HAVE_DBUS
    any = watchSleep(QDBusConnection::systemBus()) || any;
#endif
    return any;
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
        Q_EMIT woke();
    }
}

} // namespace radiobird::platform
