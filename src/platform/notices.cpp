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
        connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
            m_known = Known::Absent;
            m_songId = 0;
        });
        ask();
    }

    bool show(const QString& title, const QString& text, Notice kind)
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
        // A song's notice takes the place of the one before it, still shown or not.
        const bool song = kind == Notice::Song;
        notify << u"Radiobird"_s << (song ? m_songId : 0U) << u"com.ktechpit.radiobird"_s << title << body
               << QStringList() << hints << kShownMs;
        if (!song) {
            return m_bus.send(notify);
        }
        const QDBusPendingCall pending = m_bus.asyncCall(notify);
        if (pending.isFinished() && pending.isError()) {
            return false;
        }
        auto* const call = new QDBusPendingCallWatcher(pending, this);
        connect(call, &QDBusPendingCallWatcher::finished, this, [this, call] {
            call->deleteLater();
            const QDBusPendingReply<uint> reply = *call;
            if (!reply.isError()) {
                m_songId = reply.value();
            }
        });
        return true;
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
    /// The service's number for the last song's notice, 0 before the first.
    uint m_songId = 0;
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

bool showNotice(const QString& title, const QString& text, Notice kind)
{
    NoticeService* const notices = service();
    return notices != nullptr && notices->show(title, text, kind);
}

#else

void prepareNotices() {}

bool showNotice(const QString& title, const QString& text, Notice kind)
{
    Q_UNUSED(title)
    Q_UNUSED(text)
    Q_UNUSED(kind)
    return false;
}

#endif

} // namespace radiobird::platform
