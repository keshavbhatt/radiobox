#include "platform/notices.h"

#ifdef RADIOBIRD_HAVE_DBUS
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QPointer>
#include <QVariantMap>
#endif

using namespace Qt::StringLiterals;

namespace radiobird::platform {

#ifdef RADIOBIRD_HAVE_DBUS

namespace {

constexpr int kShownMs = 5000;
constexpr auto kService = "org.freedesktop.Notifications";
constexpr auto kPath = "/org/freedesktop/Notifications";

/// What is known of the notification service, learnt by asking without waiting and kept up
/// to date as it comes and goes.
class NoticeService : public QObject
{
public:
    enum class Known : quint8 { NotYet, There, Absent };

    explicit NoticeService(QObject* parent)
        : QObject(parent)
        , m_bus(QDBusConnection::sessionBus())
    {
        if (!m_bus.isConnected()) {
            m_known = Known::Absent;
            return;
        }
        auto* const watcher = new QDBusServiceWatcher(QLatin1StringView(kService), m_bus,
                                                      QDBusServiceWatcher::WatchForOwnerChange, this);
        connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &NoticeService::ask);
        connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] { m_known = Known::Absent; });
        ask();
    }

    bool show(const QString& title, const QString& text)
    {
        if (m_known == Known::Absent) {
            return false;
        }
        // The specification lets a service read markup in the text: Plasma and GNOME do. Until
        // the service has said, it is taken to.
        const QString body = m_known == Known::There && !m_markup ? text : text.toHtmlEscaped();
        QDBusMessage notify = QDBusMessage::createMethodCall(QLatin1StringView(kService), QLatin1StringView(kPath),
                                                             QLatin1StringView(kService), u"Notify"_s);
        QVariantMap hints;
        hints.insert(u"desktop-entry"_s, u"com.ktechpit.radiobird"_s);
        hints.insert(u"transient"_s, true);
        notify << u"Radiobird"_s << 0U << u"com.ktechpit.radiobird"_s << title << body << QStringList() << hints
               << kShownMs;
        return m_bus.send(notify);
    }

private:
    void ask()
    {
        const QDBusMessage capabilities = QDBusMessage::createMethodCall(
            QLatin1StringView(kService), QLatin1StringView(kPath), QLatin1StringView(kService), u"GetCapabilities"_s);
        auto* const call = new QDBusPendingCallWatcher(m_bus.asyncCall(capabilities), this);
        connect(call, &QDBusPendingCallWatcher::finished, this, [this, call] {
            call->deleteLater();
            const QDBusPendingReply<QStringList> reply = *call;
            if (reply.isError()) {
                m_known = Known::Absent;
                return;
            }
            m_known = Known::There;
            m_markup = reply.value().contains(u"body-markup"_s);
        });
    }

    QDBusConnection m_bus;
    Known m_known = Known::NotYet;
    bool m_markup = true;
};

NoticeService* service()
{
    static QPointer<NoticeService> instance;
    if (instance == nullptr && QCoreApplication::instance() != nullptr) {
        instance = new NoticeService(QCoreApplication::instance());
    }
    return instance;
}

} // namespace

void prepareNotices()
{
    service();
}

bool showNotice(const QString& title, const QString& text)
{
    NoticeService* const notices = service();
    return notices != nullptr && notices->show(title, text);
}

#else

void prepareNotices() {}

bool showNotice(const QString& title, const QString& text)
{
    Q_UNUSED(title)
    Q_UNUSED(text)
    return false;
}

#endif

} // namespace radiobird::platform
