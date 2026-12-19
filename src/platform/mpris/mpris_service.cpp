#include "platform/mpris/mpris_service.h"

#include "platform/media_controls.h"
#include "platform/mpris/mpris_adaptors.h"
#include "platform/platform_logging.h"

#include <QCoreApplication>
#include <QDBusConnectionInterface>
#include <QDBusError>
#include <QDBusMessage>

using namespace Qt::StringLiterals;

namespace radiobird::platform {

MprisService::MprisService(MediaControls* controls, QObject* parent)
    : QObject(parent)
    , m_controls(controls)
    , m_object(new QObject(this))
    , m_connection(u"radiobird-mpris-none"_s)
{
    new MprisRootAdaptor(controls, m_object);
    new MprisPlayerAdaptor(controls, m_object);
    m_sent = mpris::playerState(*controls);
    connect(controls, &MediaControls::changed, this, &MprisService::onChanged);
}

MprisService::~MprisService()
{
    if (!m_serviceName.isEmpty() && m_connection.isConnected()) {
        m_connection.unregisterObject(QString::fromLatin1(mpris::kObjectPath));
        m_connection.unregisterService(m_serviceName);
    }
}

bool MprisService::registerOn(const QDBusConnection& connection)
{
    if (!connection.isConnected()) {
        qCInfo(lcPlatform) << "no media controls: no session bus";
        return false;
    }
    m_connection = connection;
    if (!m_connection.registerObject(QString::fromLatin1(mpris::kObjectPath), m_object,
                                     QDBusConnection::ExportAdaptors)) {
        qCWarning(lcPlatform) << "no media controls:" << m_connection.lastError().message();
        return false;
    }
    const QString base = u"org.mpris.MediaPlayer2."_s + m_controls->identity().name;
    const QStringList names{base,
                            base + u".instance"_s + QString::number(QCoreApplication::applicationPid())};
    for (const QString& name : names) {
        if (m_connection.registerService(name)) {
            m_serviceName = name;
            m_sent = mpris::playerState(*m_controls);
            qCDebug(lcPlatform) << "media controls as" << name;
            return true;
        }
    }
    qCWarning(lcPlatform) << "no media controls:" << m_connection.lastError().message();
    m_connection.unregisterObject(QString::fromLatin1(mpris::kObjectPath));
    return false;
}

void MprisService::onChanged()
{
    const QVariantMap now = mpris::playerState(*m_controls);
    const QVariantMap changed = mpris::changes(m_sent, now);
    m_sent = now;
    if (changed.isEmpty() || m_serviceName.isEmpty()) {
        return;
    }
    QDBusMessage signal =
        QDBusMessage::createSignal(QString::fromLatin1(mpris::kObjectPath),
                                   u"org.freedesktop.DBus.Properties"_s, u"PropertiesChanged"_s);
    signal << QString::fromLatin1(mpris::kPlayerInterface) << changed << QStringList();
    m_connection.send(signal);
}

} // namespace radiobird::platform
