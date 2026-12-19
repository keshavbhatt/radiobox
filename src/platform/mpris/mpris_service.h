#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QString>
#include <QVariantMap>

namespace radiobird::platform {

class MediaControls;

/// Puts a MediaControls on a bus as an MPRIS2 player: the object with both interfaces at
/// /org/mpris/MediaPlayer2 and the name org.mpris.MediaPlayer2.<name> (with .instance<pid>
/// added when another copy holds it, as the spec asks). Every change of the controls goes out
/// as one PropertiesChanged signal with what changed.
class MprisService : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(MprisService)

public:
    explicit MprisService(MediaControls* controls, QObject* parent = nullptr);
    ~MprisService() override;

    /// Registers the object and takes the name. False when the bus is not there or refuses.
    bool registerOn(const QDBusConnection& connection);
    /// The bus name taken; empty before registerOn().
    [[nodiscard]] QString serviceName() const { return m_serviceName; }
    /// The object that carries the two adaptors, for tests that call them directly.
    [[nodiscard]] QObject* object() const { return m_object; }

private:
    void onChanged();

    MediaControls* m_controls;
    QObject* m_object;
    QDBusConnection m_connection;
    QString m_serviceName;
    QVariantMap m_sent;
};

} // namespace radiobird::platform
