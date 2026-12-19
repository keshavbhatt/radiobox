#include "platform/notices.h"

#ifdef RADIOBIRD_HAVE_DBUS
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QVariantMap>
#endif

using namespace Qt::StringLiterals;

namespace radiobird::platform {

namespace {

constexpr int kShownMs = 5000;

} // namespace

bool showNotice(const QString& title, const QString& text)
{
#ifdef RADIOBIRD_HAVE_DBUS
    QDBusConnection bus = QDBusConnection::sessionBus();
    const QString service = u"org.freedesktop.Notifications"_s;
    if (!bus.isConnected() || bus.interface() == nullptr || !bus.interface()->isServiceRegistered(service)) {
        return false;
    }
    QDBusMessage notify = QDBusMessage::createMethodCall(service, u"/org/freedesktop/Notifications"_s, service,
                                                         u"Notify"_s);
    QVariantMap hints;
    hints.insert(u"desktop-entry"_s, u"com.ktechpit.radiobird"_s);
    hints.insert(u"transient"_s, true);
    notify << u"Radiobird"_s << 0U << u"com.ktechpit.radiobird"_s << title << text << QStringList() << hints
           << kShownMs;
    // Not waited for: a slow notification service never holds the window.
    return bus.send(notify);
#else
    Q_UNUSED(title)
    Q_UNUSED(text)
    return false;
#endif
}

} // namespace radiobird::platform
