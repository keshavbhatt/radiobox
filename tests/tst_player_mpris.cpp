#include "platform/autostart.h"
#include "platform/media_controls.h"
#include "platform/mpris/mpris_adaptors.h"
#include "platform/notices.h"
#include "platform/mpris/mpris_service.h"
#include "platform/wake_watcher.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusContext>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusVariant>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QTimer>

using namespace Qt::StringLiterals;
using namespace radiobox::platform;

namespace {

constexpr int kWait = 5000;

MediaControls::Identity identity()
{
    return MediaControls::Identity{.name = u"radioboxtest"_s,
                                   .displayName = u"Radiobox"_s,
                                   .desktopEntry = u"com.ktechpit.radiobox"_s};
}

const NowPlaying kSong{.title = u"Saawan Aaya"_s,
                       .artist = u"Shreya Nair"_s,
                       .station = u"Bollywood Gold"_s,
                       .artUrl = QUrl::fromLocalFile(u"/tmp/covers/a.jpg"_s)};

/// D-Bus maps arrive as QDBusArgument inside a QVariant.
QVariantMap mapOf(const QVariant& value)
{
    if (value.canConvert<QDBusArgument>()) {
        QVariantMap map;
        value.value<QDBusArgument>() >> map;
        return map;
    }
    return value.toMap();
}

} // namespace

/// Catches PropertiesChanged on a bus; D-Bus signals reach only slots named by signature.
class PropertiesWatcher : public QObject
{
    Q_OBJECT

public:
    QList<QVariantMap> changes;

public Q_SLOTS:
    void onChanged(const QString& interface, const QVariantMap& changed, const QStringList& invalidated)
    {
        Q_UNUSED(invalidated)
        if (interface == QLatin1StringView(mpris::kPlayerInterface)) {
            changes.append(changed);
        }
    }
};

/// The desktop's notification service, as Plasma and GNOME offer it: reads markup in a notice's
/// text.
class FakeNotifications : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")

public:
    QStringList bodies;
    /// The replaces_id each notice came with.
    QList<uint> replaced;

public Q_SLOTS:
    QStringList GetCapabilities() { return {u"body"_s, u"body-markup"_s}; }
    uint Notify(const QString& app, uint replaces, const QString& icon, const QString& summary, const QString& body,
                const QStringList& actions, const QVariantMap& hints, int timeout)
    {
        Q_UNUSED(app)
        Q_UNUSED(icon)
        Q_UNUSED(summary)
        Q_UNUSED(actions)
        Q_UNUSED(hints)
        Q_UNUSED(timeout)
        bodies << body;
        replaced << replaces;
        // As the specification asks: a replaced notice keeps its number, a new one gets the next.
        return replaces != 0 ? replaces : uint(100 + bodies.size());
    }
};

/// The Background portal of a Flatpak: answers each request on the path the caller's token
/// names, with a yes or a no as the test sets.
class FakeBackgroundPortal : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.Background")

public:
    uint response = 0;
    bool grant = true;
    bool fail = false;
    QList<QVariantMap> asked;

public Q_SLOTS:
    QDBusObjectPath RequestBackground(const QString& parent, const QVariantMap& options)
    {
        Q_UNUSED(parent)
        asked << options;
        if (fail) {
            sendErrorReply(QDBusError::AccessDenied, u"refused"_s);
            return {};
        }
        QString sender = message().service().mid(1);
        sender.replace(u'.', u'_');
        const QString path =
            u"/org/freedesktop/portal/desktop/request/"_s + sender + u'/' + options.value(u"handle_token"_s).toString();
        QDBusConnection bus = connection();
        const uint answer = response;
        const bool granted = grant;
        // The answer comes after the reply, as the portal's dialog takes a while.
        QTimer::singleShot(20, this, [bus, path, answer, granted]() mutable {
            QDBusMessage signal =
                QDBusMessage::createSignal(path, u"org.freedesktop.portal.Request"_s, u"Response"_s);
            signal << answer << QVariantMap{{u"background"_s, granted}, {u"autostart"_s, granted}};
            bus.send(signal);
        });
        return QDBusObjectPath(path);
    }
};

/// The desktop's media controls: what MPRIS shows of the controls, what its calls ask of the
/// app, and the whole service on a private bus; logind's sleep signal for the wake watcher.
class TestPlayerMpris : public QObject
{
    Q_OBJECT

private:
    QProcess m_daemon;
    QString m_address;

    QDBusConnection bus(const QString& name) { return QDBusConnection::connectToBus(m_address, name); }

private Q_SLOTS:
    void initTestCase()
    {
        if (QStandardPaths::findExecutable(u"dbus-daemon"_s).isEmpty()) {
            return;
        }
        // A program of the host: not run on the libraries the tests may be pointed at.
        QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
        environment.remove(u"LD_LIBRARY_PATH"_s);
        m_daemon.setProcessEnvironment(environment);
        m_daemon.start(u"dbus-daemon"_s, {u"--session"_s, u"--nofork"_s, u"--print-address=1"_s});
        if (m_daemon.waitForStarted(kWait) && m_daemon.waitForReadyRead(kWait)) {
            m_address = QString::fromUtf8(m_daemon.readLine()).trimmed();
            // The session bus of this test, before anything opens it: notices go there.
            qputenv("DBUS_SESSION_BUS_ADDRESS", m_address.toUtf8());
        }
    }

    void cleanupTestCase()
    {
        for (const QString& name : {u"a"_s, u"b"_s, u"c"_s, u"d"_s, u"n"_s, u"p"_s}) {
            QDBusConnection::disconnectFromBus(name);
        }
        if (m_daemon.state() != QProcess::NotRunning) {
            m_daemon.terminate();
            m_daemon.waitForFinished(kWait);
        }
    }

    void busNameFromTheSandbox_data()
    {
        QTest::addColumn<QString>("flatpak");
        QTest::addColumn<QString>("snap");
        QTest::addColumn<QString>("expected");
        QTest::newRow("Flatpak") << u"com.ktechpit.radiobox"_s << QString() << u"com.ktechpit.radiobox"_s;
        QTest::newRow("snap") << QString() << u"radiobox"_s << u"radiobox"_s;
        QTest::newRow("snap installed twice") << QString() << u"radiobox_beta"_s << u"radiobox_beta"_s;
        QTest::newRow("Flatpak wins") << u"com.ktechpit.radiobox"_s << u"radiobox"_s << u"com.ktechpit.radiobox"_s;
        QTest::newRow("neither") << QString() << QString() << u"radiobox"_s;
    }

    void busNameFromTheSandbox()
    {
        QFETCH(QString, flatpak);
        QFETCH(QString, snap);
        QFETCH(QString, expected);
        QProcessEnvironment env;
        if (!flatpak.isEmpty()) {
            env.insert(u"FLATPAK_ID"_s, flatpak);
        }
        if (!snap.isEmpty()) {
            env.insert(u"SNAP_INSTANCE_NAME"_s, snap);
        }
        QCOMPARE(MediaControls::busName(env, u"radiobox"_s), expected);
    }

    void publishedUnderTheFlatpakId()
    {
        if (m_address.isEmpty()) {
            QSKIP("no dbus-daemon for a private bus");
        }
        MediaControls controls(MediaControls::Identity{.name = u"com.ktechpit.radioboxtest"_s,
                                                       .displayName = u"Radiobox"_s,
                                                       .desktopEntry = u"com.ktechpit.radiobox"_s});
        MprisService service(&controls);
        QVERIFY(service.registerOn(bus(u"f"_s)));
        QCOMPARE(service.serviceName(), u"org.mpris.MediaPlayer2.com.ktechpit.radioboxtest"_s);
    }

    void metadata()
    {
        MediaControls controls(identity());
        QVariantMap map = mpris::metadata(controls);
        QCOMPARE(map.value(u"mpris:trackid"_s).value<QDBusObjectPath>().path(),
                 u"/com/ktechpit/radiobox/track/0"_s);
        QVERIFY(!map.contains(u"xesam:title"_s));

        // A station without titles: its name is the title.
        controls.setNowPlaying(
            NowPlaying{.title = {}, .artist = {}, .station = u"Jazz Cellar"_s, .artUrl = {}});
        map = mpris::metadata(controls);
        QCOMPARE(map.value(u"xesam:title"_s).toString(), u"Jazz Cellar"_s);
        QCOMPARE(map.value(u"xesam:album"_s).toString(), u"Jazz Cellar"_s);
        QVERIFY(!map.contains(u"xesam:artist"_s));
        QVERIFY(!map.contains(u"mpris:artUrl"_s));

        controls.setNowPlaying(kSong);
        map = mpris::metadata(controls);
        QCOMPARE(map.value(u"xesam:title"_s).toString(), u"Saawan Aaya"_s);
        QCOMPARE(map.value(u"xesam:artist"_s).toStringList(), QStringList{u"Shreya Nair"_s});
        QCOMPARE(map.value(u"xesam:album"_s).toString(), u"Bollywood Gold"_s);
        QCOMPARE(map.value(u"mpris:artUrl"_s).toString(), u"file:///tmp/covers/a.jpg"_s);
        const QString track = map.value(u"mpris:trackid"_s).value<QDBusObjectPath>().path();
        QCOMPARE(track, u"/com/ktechpit/radiobox/track/2"_s);

        // The cover arriving later is the same track.
        NowPlaying withOtherArt = kSong;
        withOtherArt.artUrl = QUrl(u"https://example.org/b.jpg"_s);
        controls.setNowPlaying(withOtherArt);
        QCOMPARE(mpris::metadata(controls).value(u"mpris:trackid"_s).value<QDBusObjectPath>().path(), track);
    }

    void changes()
    {
        const QVariantMap before{{u"A"_s, 1}, {u"B"_s, u"x"_s}};
        QCOMPARE(mpris::changes(before, before), QVariantMap());
        QCOMPARE(mpris::changes(before, QVariantMap{{u"A"_s, 2}, {u"B"_s, u"x"_s}, {u"C"_s, true}}),
                 (QVariantMap{{u"A"_s, 2}, {u"C"_s, true}}));

        MediaControls controls(identity());
        QVariantMap state = mpris::playerState(controls);
        QCOMPARE(state.value(u"PlaybackStatus"_s).toString(), u"Stopped"_s);
        QCOMPARE(state.value(u"CanPlay"_s).toBool(), false);
        controls.setNowPlaying(kSong);
        controls.setStatus(MediaControls::Status::Playing);
        const QVariantMap changed = mpris::changes(state, mpris::playerState(controls));
        QCOMPARE(changed.value(u"PlaybackStatus"_s).toString(), u"Playing"_s);
        QVERIFY(changed.contains(u"Metadata"_s));
        QCOMPARE(changed.value(u"CanPause"_s).toBool(), true);
        QVERIFY(!changed.contains(u"Volume"_s));
    }

    void callsAskTheApp()
    {
        MediaControls controls(identity());
        MprisService service(&controls);
        auto* root = service.object()->findChild<MprisRootAdaptor*>();
        auto* player = service.object()->findChild<MprisPlayerAdaptor*>();
        QVERIFY(root != nullptr && player != nullptr);
        QSignalSpy raise(&controls, &MediaControls::raiseRequested);
        QSignalSpy quit(&controls, &MediaControls::quitRequested);
        QSignalSpy playPause(&controls, &MediaControls::playPauseRequested);
        QSignalSpy play(&controls, &MediaControls::playRequested);
        QSignalSpy pause(&controls, &MediaControls::pauseRequested);
        QSignalSpy stop(&controls, &MediaControls::stopRequested);
        QSignalSpy next(&controls, &MediaControls::nextRequested);
        QSignalSpy previous(&controls, &MediaControls::previousRequested);
        QSignalSpy volume(&controls, &MediaControls::volumeRequested);

        root->Raise();
        root->Quit();
        QCOMPARE(raise.count(), 1);
        QCOMPARE(quit.count(), 1);
        QCOMPARE(root->property("Identity").toString(), u"Radiobox"_s);
        QCOMPARE(root->property("DesktopEntry").toString(), u"com.ktechpit.radiobox"_s);

        // Nothing chosen yet: nothing to play or pause, and no next station.
        player->PlayPause();
        player->Play();
        player->Pause();
        player->Next();
        player->Previous();
        QCOMPARE(playPause.count() + play.count() + pause.count() + next.count() + previous.count(), 0);

        controls.setNowPlaying(kSong);
        controls.setCanGoNext(true);
        controls.setCanGoPrevious(true);
        player->PlayPause();
        player->Play();
        player->Next();
        player->Previous();
        player->Stop();
        QCOMPARE(playPause.count(), 1);
        QCOMPARE(play.count(), 1);
        QCOMPARE(next.count(), 1);
        QCOMPARE(previous.count(), 1);
        QCOMPARE(stop.count(), 1);
        player->Pause();
        QCOMPARE(pause.count(), 0);
        controls.setStatus(MediaControls::Status::Playing);
        player->Pause();
        QCOMPARE(pause.count(), 1);
        QCOMPARE(player->property("PlaybackStatus").toString(), u"Playing"_s);

        // The volume is asked for, clamped; it shows once the app has set it.
        QVERIFY(player->setProperty("Volume", 1.7));
        QCOMPARE(volume.count(), 1);
        QCOMPARE(volume.first().first().toDouble(), 1.0);
        QCOMPARE(player->property("Volume").toDouble(), 1.0);
        controls.setVolume(0.25);
        QCOMPARE(player->property("Volume").toDouble(), 0.25);
        QCOMPARE(player->property("Position").toLongLong(), 0);
        QCOMPARE(player->property("CanSeek").toBool(), false);
    }

    void publishedOnABus()
    {
        if (m_address.isEmpty()) {
            QSKIP("no dbus-daemon for a private bus");
        }
        const QDBusConnection appBus = bus(u"a"_s);
        QDBusConnection desktop = bus(u"b"_s);
        QVERIFY(appBus.isConnected() && desktop.isConnected());

        MediaControls controls(identity());
        controls.setNowPlaying(kSong);
        MprisService service(&controls);
        QVERIFY(service.registerOn(appBus));
        QCOMPARE(service.serviceName(), u"org.mpris.MediaPlayer2.radioboxtest"_s);
        QVERIFY(desktop.interface()->isServiceRegistered(service.serviceName()));

        // The desktop reads what is shown. Both ends live on this thread, so a call waits
        // with the event loop running (BlockWithGui), or the app could not answer.
        QDBusMessage get =
            QDBusMessage::createMethodCall(service.serviceName(), QString::fromLatin1(mpris::kObjectPath),
                                           u"org.freedesktop.DBus.Properties"_s, u"GetAll"_s);
        get << QString::fromLatin1(mpris::kPlayerInterface);
        QDBusMessage all = desktop.call(get, QDBus::BlockWithGui, kWait);
        QCOMPARE(all.type(), QDBusMessage::ReplyMessage);
        const QVariantMap properties = mapOf(all.arguments().value(0));
        QCOMPARE(properties.value(u"PlaybackStatus"_s).toString(), u"Stopped"_s);
        QCOMPARE(properties.value(u"CanPlay"_s).toBool(), true);
        const QVariantMap metadata = mapOf(properties.value(u"Metadata"_s));
        QCOMPARE(metadata.value(u"xesam:title"_s).toString(), u"Saawan Aaya"_s);
        QCOMPARE(metadata.value(u"xesam:album"_s).toString(), u"Bollywood Gold"_s);

        QDBusMessage getIdentity =
            QDBusMessage::createMethodCall(service.serviceName(), QString::fromLatin1(mpris::kObjectPath),
                                           u"org.freedesktop.DBus.Properties"_s, u"Get"_s);
        getIdentity << QString::fromLatin1(mpris::kRootInterface) << u"Identity"_s;
        const QDBusMessage identityReply = desktop.call(getIdentity, QDBus::BlockWithGui, kWait);
        QCOMPARE(identityReply.type(), QDBusMessage::ReplyMessage);
        QCOMPARE(identityReply.arguments().value(0).value<QDBusVariant>().variant().toString(),
                 u"Radiobox"_s);

        // A media key: the call reaches the app.
        QSignalSpy playPause(&controls, &MediaControls::playPauseRequested);
        desktop.asyncCall(
            QDBusMessage::createMethodCall(service.serviceName(), QString::fromLatin1(mpris::kObjectPath),
                                           QString::fromLatin1(mpris::kPlayerInterface), u"PlayPause"_s));
        QVERIFY(playPause.wait(kWait));

        // The app's changes go out as one PropertiesChanged with what changed.
        PropertiesWatcher watcher;
        QVERIFY(desktop.connect(service.serviceName(), QString::fromLatin1(mpris::kObjectPath),
                                u"org.freedesktop.DBus.Properties"_s, u"PropertiesChanged"_s, &watcher,
                                SLOT(onChanged(QString, QVariantMap, QStringList))));
        controls.setStatus(MediaControls::Status::Playing);
        QTRY_COMPARE_WITH_TIMEOUT(watcher.changes.size(), 1, kWait);
        QCOMPARE(watcher.changes.first().value(u"PlaybackStatus"_s).toString(), u"Playing"_s);
        QCOMPARE(watcher.changes.first().value(u"CanPause"_s).toBool(), true);
        QVERIFY(!watcher.changes.first().contains(u"Metadata"_s));

        controls.setNowPlaying(NowPlaying{.title = u"Blue Hour in Lyon"_s,
                                          .artist = u"Camille Darcy Trio"_s,
                                          .station = u"Jazz Cellar"_s,
                                          .artUrl = {}});
        QTRY_COMPARE_WITH_TIMEOUT(watcher.changes.size(), 2, kWait);
        QCOMPARE(mapOf(watcher.changes.at(1).value(u"Metadata"_s)).value(u"xesam:title"_s).toString(),
                 u"Blue Hour in Lyon"_s);

        // A second copy of the app takes the instance name the spec gives.
        MediaControls other(identity());
        MprisService second(&other);
        QVERIFY(second.registerOn(bus(u"c"_s)));
        QVERIFY(second.serviceName().startsWith(u"org.mpris.MediaPlayer2.radioboxtest.instance"_s));
    }

    void wakeFromTheClocks()
    {
        // No logind to hear (a Flatpak): the sleep shows as time the awake clock did not count.
        WakeWatcher::Clocks clocks{.awake = 1000, .total = 5000};
        WakeWatcher watcher(nullptr, [&clocks] { return clocks; });
        QSignalSpy woke(&watcher, &WakeWatcher::woke);
        watcher.checkClocks();
        const auto pass = [&clocks](qint64 awake, qint64 asleep) {
            clocks.awake += awake;
            clocks.total += awake + asleep;
        };
        pass(5000, 0);
        watcher.checkClocks();
        pass(5000, 2000); // a busy moment, no sleep
        watcher.checkClocks();
        QCOMPARE(woke.count(), 0);
        pass(1000, 3600 * 1000);
        watcher.checkClocks();
        QCOMPARE(woke.count(), 1);
        pass(5000, 0);
        watcher.checkClocks();
        QCOMPARE(woke.count(), 1);
        // A wall clock set back, where it is one of the clocks, is no wake.
        clocks.total -= 600 * 1000;
        watcher.checkClocks();
        QCOMPARE(woke.count(), 1);

        // Read only while wanted (a station plays): nothing wakes the app while it rests, and a
        // sleep while they were not read is no wake when reading starts again.
        watcher.setClocksWanted(false);
        watcher.start();
        QVERIFY(!watcher.readsClocks());
        pass(1000, 3600 * 1000);
        watcher.setClocksWanted(true);
        QVERIFY(watcher.readsClocks());
        watcher.checkClocks();
        QCOMPARE(woke.count(), 1);
        pass(60 * 1000, 3600 * 1000);
        watcher.checkClocks();
        QCOMPARE(woke.count(), 2);
        watcher.setClocksWanted(false);
        QVERIFY(!watcher.readsClocks());
    }

    void noticesShowTitlesAsWritten()
    {
        if (m_address.isEmpty()) {
            QSKIP("no dbus-daemon for a private bus");
        }
        FakeNotifications notifications;
        QDBusConnection server = bus(u"n"_s);
        QVERIFY(server.registerObject(u"/org/freedesktop/Notifications"_s, &notifications,
                                      QDBusConnection::ExportAllSlots));
        QVERIFY(server.registerService(u"org.freedesktop.Notifications"_s));

        // A stream title is the station's text, never markup for the desktop.
        const QString title = u"<b>Tom & Jerry</b> <a href=\"https://example.org\">listen</a>"_s;
        QVERIFY(showNotice(u"Now playing"_s, title));
        QTRY_COMPARE_WITH_TIMEOUT(notifications.bodies.size(), 1, kWait);
        QCOMPARE(notifications.bodies.first(), title.toHtmlEscaped());
        // Once the service has answered, the same.
        QTest::qWait(200);
        QVERIFY(showNotice(u"Now playing"_s, title));
        QTRY_COMPARE_WITH_TIMEOUT(notifications.bodies.size(), 2, kWait);
        QCOMPARE(notifications.bodies.last(), title.toHtmlEscaped());

        // The service going away is noticed without asking the bus at each notice.
        QVERIFY(server.unregisterService(u"org.freedesktop.Notifications"_s));
        QTRY_VERIFY_WITH_TIMEOUT(!showNotice(u"Now playing"_s, title), kWait);
        QVERIFY(server.registerService(u"org.freedesktop.Notifications"_s));
        QTRY_VERIFY_WITH_TIMEOUT(showNotice(u"Now playing"_s, u"back"_s), kWait);
        QTRY_COMPARE_WITH_TIMEOUT(notifications.bodies.last(), u"back"_s, kWait);
    }

    void aSongNoticeReplacesTheLastSongs()
    {
        if (m_address.isEmpty()) {
            QSKIP("no dbus-daemon for a private bus");
        }
        FakeNotifications notifications;
        QDBusConnection server = bus(u"n"_s);
        QVERIFY(server.registerObject(u"/org/freedesktop/Notifications"_s, &notifications,
                                      QDBusConnection::ExportAllSlots));
        QVERIFY(server.registerService(u"org.freedesktop.Notifications"_s));
        // Not inside QTRY_VERIFY: it runs its expression more than once.
        QVERIFY(showNotice(u"Radio"_s, u"first"_s, Notice::Song));
        QTRY_COMPARE_WITH_TIMEOUT(notifications.bodies.size(), 1, kWait);
        const uint first = 101;
        QCOMPARE(notifications.replaced.last(), 0U);
        // The service's answer is taken without waiting; the next song replaces the first.
        QTest::qWait(200);
        QVERIFY(showNotice(u"Radio"_s, u"second"_s, Notice::Song));
        QTRY_COMPARE_WITH_TIMEOUT(notifications.bodies.size(), 2, kWait);
        QCOMPARE(notifications.replaced.last(), first);
        // A recording's notice stands on its own and leaves the song's alone.
        QVERIFY(showNotice(u"Recording saved"_s, u"a.ogg"_s));
        QTRY_COMPARE_WITH_TIMEOUT(notifications.bodies.size(), 3, kWait);
        QCOMPARE(notifications.replaced.last(), 0U);
        QTest::qWait(200);
        QVERIFY(showNotice(u"Radio"_s, u"third"_s, Notice::Song));
        QTRY_COMPARE_WITH_TIMEOUT(notifications.bodies.size(), 4, kWait);
        QCOMPARE(notifications.replaced.last(), first);
        QVERIFY(server.unregisterService(u"org.freedesktop.Notifications"_s));
        server.unregisterObject(u"/org/freedesktop/Notifications"_s);
    }

    void theAutostartPortalsNoTurnsItBackOff()
    {
        if (m_address.isEmpty()) {
            QSKIP("no dbus-daemon for a private bus");
        }
        FakeBackgroundPortal portal;
        QDBusConnection server = bus(u"p"_s);
        QVERIFY(server.registerObject(u"/org/freedesktop/portal/desktop"_s, &portal, QDBusConnection::ExportAllSlots));
        QVERIFY(server.registerService(u"org.freedesktop.portal.Desktop"_s));
        qputenv("FLATPAK_ID", "com.ktechpit.radiobox");
        QObject context;
        int refused = 0;
        const auto onRefused = [&refused] { ++refused; };

        // A yes: nothing to put back.
        QVERIFY(Autostart::set(true, &context, onRefused));
        QTRY_COMPARE_WITH_TIMEOUT(portal.asked.size(), 1, kWait);
        QVERIFY(portal.asked.last().value(u"autostart"_s).toBool());
        QCOMPARE(portal.asked.last().value(u"commandline"_s).toStringList().mid(0, 2),
                 (QStringList{u"radiobox"_s, u"--autostart"_s}));
        QTest::qWait(300);
        QCOMPARE(refused, 0);

        // The user says no in the portal's dialog, or closes it.
        portal.grant = false;
        QVERIFY(Autostart::set(true, &context, onRefused));
        QTRY_COMPARE_WITH_TIMEOUT(refused, 1, kWait);
        portal.grant = true;
        portal.response = 1;
        QVERIFY(Autostart::set(true, &context, onRefused));
        QTRY_COMPARE_WITH_TIMEOUT(refused, 2, kWait);

        // Turning it off has nothing to put back.
        portal.response = 0;
        portal.grant = false;
        QVERIFY(Autostart::set(false, &context, onRefused));
        QTRY_COMPARE_WITH_TIMEOUT(portal.asked.size(), 4, kWait);
        QVERIFY(!portal.asked.last().value(u"autostart"_s).toBool());
        QTest::qWait(300);
        QCOMPARE(refused, 2);

        // The portal fails: the same as a no.
        portal.fail = true;
        QVERIFY(Autostart::set(true, &context, onRefused));
        QTRY_COMPARE_WITH_TIMEOUT(refused, 3, kWait);
        qunsetenv("FLATPAK_ID");
        QVERIFY(server.unregisterService(u"org.freedesktop.portal.Desktop"_s));
        server.unregisterObject(u"/org/freedesktop/portal/desktop"_s);
    }

    void wakeFromLogind()
    {
        if (m_address.isEmpty()) {
            QSKIP("no dbus-daemon for a private bus");
        }
        QDBusConnection logind = bus(u"d"_s);
        QVERIFY(logind.registerService(u"org.freedesktop.login1"_s));
        WakeWatcher::Clocks clocks{.awake = 1000, .total = 1000};
        WakeWatcher watcher(nullptr, [&clocks] { return clocks; });
        watcher.checkClocks();
        QVERIFY(watcher.watchSleep(bus(u"a"_s)));
        QSignalSpy sleeping(&watcher, &WakeWatcher::aboutToSleep);
        QSignalSpy woke(&watcher, &WakeWatcher::woke);

        for (const bool going : {true, false}) {
            QDBusMessage signal = QDBusMessage::createSignal(
                u"/org/freedesktop/login1"_s, u"org.freedesktop.login1.Manager"_s, u"PrepareForSleep"_s);
            signal << going;
            QVERIFY(logind.send(signal));
        }
        QTRY_COMPARE_WITH_TIMEOUT(woke.count(), 1, kWait);
        QCOMPARE(sleeping.count(), 1);
        // The clocks then show the same sleep: one wake, one reconnection.
        clocks.awake += 2000;
        clocks.total += 2000 + 600 * 1000;
        watcher.checkClocks();
        QCOMPARE(woke.count(), 1);
    }
};

QTEST_GUILESS_MAIN(TestPlayerMpris)
#include "tst_player_mpris.moc"
