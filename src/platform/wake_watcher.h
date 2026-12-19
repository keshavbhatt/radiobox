#pragma once

#include <QObject>

#ifdef RADIOBIRD_HAVE_DBUS
#include <QDBusConnection>
#endif

namespace radiobird::platform {

/// Tells the app when a stream is worth fetching again at once (P3): the computer woke from
/// sleep, or the network came back. On Linux sleep and wake come from logind
/// (org.freedesktop.login1 PrepareForSleep on the system bus); the network from Qt's network
/// information backend, where the system has one. Each part that is missing is simply quiet.
class WakeWatcher : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(WakeWatcher)

public:
    explicit WakeWatcher(QObject* parent = nullptr);
    ~WakeWatcher() override;

    /// Starts watching; false when neither sleep nor the network can be watched here.
    bool start();
#ifdef RADIOBIRD_HAVE_DBUS
    /// Watches logind on this bus instead of the system bus (tests use a private one).
    bool watchSleep(const QDBusConnection& bus);
#endif

Q_SIGNALS:
    void aboutToSleep();
    void woke();
    /// The network is reachable again after it was not.
    void networkReturned();

private Q_SLOTS:
    // A D-Bus signal reaches only a slot named by its signature.
    void onPrepareForSleep(bool sleeping);

private:
    bool watchNetwork();

    bool m_offline = false;
};

} // namespace radiobird::platform
