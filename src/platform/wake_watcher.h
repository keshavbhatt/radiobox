#pragma once

#include <QObject>
#include <QTimer>

#include <functional>

#ifdef RADIOBIRD_HAVE_DBUS
#include <QDBusConnection>
#endif

namespace radiobird::platform {

/// Tells the app when a stream is worth fetching again at once (P3): the computer woke from
/// sleep, or the network came back. Sleep shows on every platform as time that passed on the
/// clock that counts it while the clock that does not stood still, read every few seconds
/// (a Flatpak cannot hear logind); on Linux also from logind (org.freedesktop.login1
/// PrepareForSleep on the system bus) where the app may listen. The network comes from Qt's
/// network information backend, where the system has one. A part that is missing is quiet.
class WakeWatcher : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(WakeWatcher)

public:
    /// Two clocks in milliseconds: `awake` stands still while the computer sleeps, `total`
    /// does not (on Linux CLOCK_MONOTONIC and CLOCK_BOOTTIME; elsewhere the steady clock and
    /// the wall clock).
    struct Clocks
    {
        qint64 awake = 0;
        qint64 total = 0;
    };
    using ClockSource = std::function<Clocks()>;
    /// How long a sleep must be to count, and how often the clocks are read.
    static constexpr qint64 kSleptMs = 10000;
    static constexpr int kCheckMs = 5000;

    explicit WakeWatcher(QObject* parent = nullptr, ClockSource clocks = {});
    ~WakeWatcher() override;

    /// Reads the clocks now (the timer does it every kCheckMs; tests call it).
    void checkClocks();

    /// Starts watching: logind and the network where they can be, and the clocks while they are
    /// wanted.
    void start();
    /// Whether the clocks are read every kCheckMs: only while a wake has something to do (a
    /// station plays), so nothing wakes the app every few seconds while it rests. Reading starts
    /// from the clocks as they are now: a sleep before it is not taken for a wake.
    void setClocksWanted(bool wanted);
    [[nodiscard]] bool readsClocks() const { return m_check.isActive(); }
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
    /// woke(), once for one wake however many ways it was seen.
    void announceWake(const char* how);

    bool m_offline = false;
    bool m_started = false;
    bool m_clocksWanted = true;
    ClockSource m_clocks;
    Clocks m_last;
    QTimer m_check;
    /// When woke() was last sent, on the awake clock; -1 never.
    qint64 m_wokeAt = -1;
};

} // namespace radiobird::platform
