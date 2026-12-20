// Radiobox on the desktop: a signal quits even while closing would only hide the window, the
// media controls' Raise and Quit go through the desk, and a profile starts with the computer
// through an entry of its own.

#include "app/adapters/media_link.h"
#include "app/command_line.h"
#include "app/quit_signals.h"
#include "tk/ui/overlays.h"
#include "platform/autostart.h"
#include "platform/media_controls.h"
#include "ui/model/fake_data.h"
#include "ui/model/fake_options.h"
#include "ui/model/fake_player_tools.h"
#include "ui/model/sources.h"
#include "ui/player/player_screens.h"
#include "ui/player/small_player.h"
#include "ui/shell/desk.h"
#include "ui/shell/main_window.h"
#include "ui/sheets/station_sheet.h"
#include "ui/sheets/transfer_sheets.h"
#include "ui/shell/top_bar.h"
#include "ui/shell/tray.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QLabel>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <csignal>
#include <functional>

using namespace Qt::StringLiterals;
using namespace radiobox;
using namespace radiobox::ui;

namespace {

struct Window
{
    model::FakeData data;
    model::FakePlayerTools tools{*data.player()};
    model::FakeOptions options;
    MainWindow window{
        Sources{*data.catalogue(), *data.library(), *data.player(), data.recordings(), &tools, &options}};

    Window()
    {
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        window.desk()->setTrayAvailable(true);
    }
};

} // namespace

class TstDesktop : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void aSignalQuitsWhileTheWindowWouldCloseToTheTray()
    {
#ifndef Q_OS_UNIX
        QSKIP("A session ends an app with a signal only on Linux");
#endif
        Window w;
        QVERIFY(w.options.value(model::Option::CloseToTray).toBool());
        app::quitOnSignals(*qApp);
        // As the session does at logout: the window is open, and closing it would only hide it.
        QTimer::singleShot(100, qApp, [] { std::raise(SIGTERM); });
        QTimer::singleShot(5000, qApp, [] { QCoreApplication::exit(7); });
        QCOMPARE(QCoreApplication::exec(), 0);
        QVERIFY(w.window.desk()->closeNote() == nullptr);
    }

    void mediaControlsRaiseAndQuitThroughTheDesk()
    {
        Window w;
        Desk* desk = w.window.desk();
        platform::MediaControls controls(
            {.name = u"radiobox-tst"_s, .displayName = u"Radiobox"_s, .desktopEntry = u"com.ktechpit.radiobox"_s});
        app::MediaLink link(controls, *w.data.player(), *w.data.library(), w.window,
                            app::MediaLink::Hooks{.raise = [desk] { desk->raiseWindow(); },
                                                  .quit = [desk] { desk->quit(); }});

        // From the tray.
        w.options.setValue(model::Option::CloseNoteOff, true);
        w.window.close();
        QVERIFY(!w.window.isVisible());
        Q_EMIT controls.raiseRequested();
        QVERIFY(w.window.isVisible());

        // From the small player: the window comes back in its place, never both missing.
        player::PlayerScreens* screens = w.window.playerScreens();
        QVERIFY(screens != nullptr);
        screens->openSmallPlayer();
        QTRY_VERIFY(screens->smallPlayer() != nullptr && screens->smallPlayer()->isVisible());
        Q_EMIT controls.raiseRequested();
        QTRY_VERIFY(w.window.isVisible());
        QVERIFY(screens->smallPlayer() == nullptr || !screens->smallPlayer()->isVisible());

        // Quit quits: no note that the station plays on.
        QSignalSpy quit(desk, &Desk::quitRequested);
        Q_EMIT controls.quitRequested();
        QCOMPARE(quit.size(), 1);
        QVERIFY(desk->closeNote() == nullptr);
    }

    void theCloseNoteSaysWhatPlaysOn()
    {
        Window w;
        QVERIFY(w.data.apply(u"bar:stopped"_s));
        w.window.close();
        QCoreApplication::processEvents();
        tk::ui::Sheet* note = w.window.desk()->closeNote();
        QVERIFY(note != nullptr);
        QStringList words;
        for (const QLabel* l : note->findChildren<QLabel*>()) {
            words << l->text();
        }
        // Nothing plays: no station plays on.
        QVERIFY2(words.contains(u"Radiobox is in the tray"_s), qPrintable(words.join(u'|')));
        QVERIFY(!words.join(u' ').contains(u"plays on"_s));
    }

    void theTrayMenuReadsWellOnThePanel()
    {
        Window w;
        Tray* tray = w.window.desk()->tray();
        QVERIFY(tray != nullptr);
        QVERIFY(w.data.apply(u"bar:playing"_s));

        // The panel draws the menu from the actions: no line of it is empty.
        const auto emptyLines = [](QMenu* menu) {
            QStringList empty;
            const std::function<void(QMenu*)> walk = [&](QMenu* m) {
                for (QAction* a : m->actions()) {
                    if (!a->isSeparator() && a->text().isEmpty()) {
                        empty << a->objectName();
                    }
                    if (a->menu() != nullptr) {
                        walk(a->menu());
                    }
                }
            };
            walk(menu);
            return empty;
        };
        tray->fill();
        QVERIFY2(emptyLines(tray->menu()).isEmpty(), qPrintable(emptyLines(tray->menu()).join(u',')));
        bool favourites = false;
        for (QAction* a : tray->menu()->actions()) {
            favourites = favourites || a->text() == u"Favourites"_s;
        }
        QVERIFY(favourites);

        // Opened again and again, the menu keeps one sleep timer menu.
        tray->fill();
        tray->fill();
        QCOMPARE(tray->menu()->findChildren<QMenu*>().size(), 1);

        // The middle button plays or stops.
        QVERIFY(w.data.player()->state().isActive());
        Q_EMIT tray->icon()->activated(QSystemTrayIcon::MiddleClick);
        QVERIFY(!w.data.player()->state().isActive());
        Q_EMIT tray->icon()->activated(QSystemTrayIcon::MiddleClick);
        QVERIFY(w.data.player()->state().isActive());
    }

    void theCommandLineReadsWhatItIsGiven()
    {
        using Kind = app::Command::Kind;
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QFile list(dir.filePath(u"my stations.m3u"_s));
        QVERIFY(list.open(QIODevice::WriteOnly));
        list.write("#EXTM3U\nhttps://one.example/live\n");
        list.close();

        QVERIFY(app::Command::parse(false, false, {}, dir.path()).isActivate());
        QCOMPARE(app::Command::parse(true, false, {}, dir.path()).kind, Kind::PlayStop);
        QCOMPARE(app::Command::parse(false, true, {}, dir.path()).kind, Kind::Next);
        const app::Command web = app::Command::parse(false, false, {u"https://one.example/live"_s}, dir.path());
        QCOMPARE(web.kind, Kind::Open);
        QCOMPARE(web.what, u"https://one.example/live"_s);
        // A file is named in full: the Radiobox that runs may have started elsewhere.
        QCOMPARE(app::Command::parse(false, false, {u"my stations.m3u"_s}, dir.path()).what, list.fileName());
        QCOMPARE(app::Command::parse(false, false, {QUrl::fromLocalFile(list.fileName()).toString()}, u"/"_s).what,
                 list.fileName());
        // Words, as a shell splits them.
        QCOMPARE(app::Command::parse(false, false, {u"Radio"_s, u"Paradise"_s}, dir.path()).what, u"Radio Paradise"_s);
        // Through the second start's message unchanged.
        for (const app::Command& c : {web, app::Command::parse(true, false, {}, {}), app::Command::parse(false, true, {}, {}),
                                      app::Command{}}) {
            const app::Command back = app::Command::fromJson(c.toJson());
            QCOMPARE(back.kind, c.kind);
            QCOMPARE(back.what, c.what);
        }

        Window w;
        ui::model::Player& player = *w.data.player();
        // Play or stop, and the next favourite, leave the window as it is.
        const bool wasActive = player.state().isActive();
        app::runCommand(app::Command::parse(true, false, {}, {}), w.window, player);
        QCOMPARE(player.state().isActive(), !wasActive);
        app::runCommand(app::Command::parse(true, false, {}, {}), w.window, player);
        QCOMPARE(player.state().isActive(), wasActive);
        const QString before = player.state().station.id;
        app::runCommand(app::Command::parse(false, true, {}, {}), w.window, player);
        QVERIFY(player.state().station.id != before);

        // An address is checked in Add a station.
        app::runCommand(web, w.window, player);
        auto* add = w.window.findChild<ui::StationSheet*>();
        QVERIFY(add != nullptr);
        QCOMPARE(add->address()->text(), u"https://one.example/live"_s);
        add->finish(false);
        QCoreApplication::processEvents();
        // A file is read for Import.
        app::runCommand(app::Command::parse(false, false, {list.fileName()}, {}), w.window, player);
        QTRY_VERIFY(w.window.findChild<ui::ImportReadSheet*>() != nullptr);
        w.window.findChild<ui::ImportReadSheet*>()->finish(false);
        QCoreApplication::processEvents();
        // Words are looked for.
        app::runCommand(app::Command::parse(false, false, {u"jazz"_s}, dir.path()), w.window, player);
        QCOMPARE(w.window.topBar()->search()->text(), u"jazz"_s);
    }

    void aProfileStartsWithTheComputerThroughItsOwnEntry()
    {
#ifdef Q_OS_WIN
        QSKIP("Not offered on Windows yet (FEATURES W1)");
#endif
        QTemporaryDir config;
        QVERIFY(config.isValid());
        const QByteArray before = qgetenv("XDG_CONFIG_HOME");
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        qunsetenv("FLATPAK_ID");
        const QString name = QCoreApplication::applicationName();
        const QString usual = config.filePath(u"autostart/com.ktechpit.radiobox.desktop"_s);

        QCoreApplication::setApplicationName(u"radiobox-scratch"_s);
        const QString own = config.filePath(u"autostart/com.ktechpit.radiobox-scratch.desktop"_s);
        QCOMPARE(platform::Autostart::entryPath(), own);
        QVERIFY(platform::Autostart::set(true));
        QFile entry(own);
        QVERIFY(entry.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(entry.readAll());
        QVERIFY2(text.contains(u"\" --autostart --profile scratch\n"_s), qPrintable(text));
        QVERIFY(text.contains(u"Exec=\""_s + QCoreApplication::applicationFilePath() + u'"'));
        QVERIFY(!QFile::exists(usual));
        QVERIFY(platform::Autostart::set(false));
        QVERIFY(!QFile::exists(own));

        // The usual profile: the entry the packages name.
        QCoreApplication::setApplicationName(u"radiobox"_s);
        QCOMPARE(platform::Autostart::entryPath(), usual);
        QVERIFY(platform::Autostart::set(true));
        QFile plain(usual);
        QVERIFY(plain.open(QIODevice::ReadOnly));
        const QString plainText = QString::fromUtf8(plain.readAll());
        QVERIFY2(plainText.contains(u"\" --autostart\n"_s), qPrintable(plainText));
        QVERIFY(!plainText.contains(u"--profile"_s));
        QVERIFY(platform::Autostart::set(false));
        QVERIFY(!QFile::exists(usual));

        QCoreApplication::setApplicationName(name);
        if (before.isEmpty()) {
            qunsetenv("XDG_CONFIG_HOME");
        } else {
            qputenv("XDG_CONFIG_HOME", before);
        }
    }
};

QTEST_MAIN(TstDesktop)
#include "tst_desktop.moc"
