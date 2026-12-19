#include "platform/autostart_portal.h"

#include "platform/platform_logging.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

using namespace Qt::StringLiterals;

namespace radiobird::platform {

namespace {

constexpr auto kService = "org.freedesktop.portal.Desktop";
constexpr auto kRequest = "org.freedesktop.portal.Request";

} // namespace

AutostartPortal::AutostartPortal(bool on, QObject* context, std::function<void()> refused)
    : QObject(QCoreApplication::instance())
    , m_on(on)
    , m_context(context)
    , m_refused(std::move(refused))
{
}

bool AutostartPortal::ask(bool on, const QStringList& commandline, QObject* context, std::function<void()> refused)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || QCoreApplication::instance() == nullptr) {
        return false;
    }
    static int asked = 0;
    const QString token = u"radiobird_autostart_%1"_s.arg(++asked);
    // The portal answers on a path made of this connection's name and the token; listening
    // before asking cannot miss an answer that comes at once.
    QString sender = bus.baseService();
    sender.remove(0, 1).replace(u'.', u'_');
    auto* const request = new AutostartPortal(on, context, std::move(refused));
    request->listen(u"/org/freedesktop/portal/desktop/request/"_s + sender + u'/' + token);

    QDBusMessage message = QDBusMessage::createMethodCall(QLatin1StringView(kService),
                                                          u"/org/freedesktop/portal/desktop"_s,
                                                          u"org.freedesktop.portal.Background"_s, u"RequestBackground"_s);
    QVariantMap options;
    options.insert(u"handle_token"_s, token);
    options.insert(u"reason"_s, QCoreApplication::translate("radiobird::platform", "To start with the computer"));
    options.insert(u"autostart"_s, on);
    options.insert(u"commandline"_s, commandline);
    options.insert(u"dbus-activatable"_s, false);
    message << QString() << options;
    auto* const call = new QDBusPendingCallWatcher(bus.asyncCall(message), request);
    connect(call, &QDBusPendingCallWatcher::finished, request, [request, call] {
        call->deleteLater();
        const QDBusPendingReply<QDBusObjectPath> reply = *call;
        if (reply.isError()) {
            qCWarning(lcPlatform) << "the Background portal did not answer:" << reply.error().message();
            request->finish(false);
            return;
        }
        // An older portal names its own path.
        if (const QString path = reply.value().path(); path != request->m_path) {
            request->listen(path);
        }
    });
    return true;
}

void AutostartPortal::listen(const QString& path)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!m_path.isEmpty()) {
        bus.disconnect(QLatin1StringView(kService), m_path, QLatin1StringView(kRequest), u"Response"_s, this,
                       SLOT(onResponse(uint, QVariantMap)));
    }
    m_path = path;
    bus.connect(QLatin1StringView(kService), m_path, QLatin1StringView(kRequest), u"Response"_s, this,
                SLOT(onResponse(uint, QVariantMap)));
}

void AutostartPortal::onResponse(uint response, const QVariantMap& results)
{
    finish(response == 0 && results.value(u"autostart"_s).toBool() == m_on);
}

void AutostartPortal::finish(bool granted)
{
    if (m_path.isEmpty()) {
        return;
    }
    QDBusConnection::sessionBus().disconnect(QLatin1StringView(kService), m_path, QLatin1StringView(kRequest),
                                             u"Response"_s, this, SLOT(onResponse(uint, QVariantMap)));
    m_path.clear();
    if (!granted && m_on && m_context != nullptr && m_refused) {
        m_refused();
    }
    deleteLater();
}

} // namespace radiobird::platform
