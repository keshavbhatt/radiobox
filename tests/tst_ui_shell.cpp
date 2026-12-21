// The window's place on the desktop, on the fake sources: the welcome once per profile, closing
// to the tray with its note, quitting when there is no tray, a second start bringing the window
// back, the keys set from the one shortcut table that the sheet shows, and the main menu's sheets.

#include "send_to_primary.h"
#include "core/single_instance.h"
#include "tk/ui/overlays.h"
#include "tk/ui/shared.h"
#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "tk/ui/testing.h"
#include "ui/look.h"
#include "ui/model/fake_data.h"
#include "ui/model/fake_options.h"
#include "ui/model/fake_player_tools.h"
#include "ui/model/sources.h"
#include "ui/pages/favourites_page.h"
#include "ui/pages/history_page.h"
#include "ui/pages/page.h"
#include "ui/shell/playing_bar.h"
#include "ui/parts/menus.h"
#include "ui/parts/rows.h"
#include "ui/player/alarm_sheet.h"
#include "ui/player/equalizer_panel.h"
#include "ui/player/small_player.h"
#include "ui/player/player_screens.h"
#include "ui/player/sleep_menu.h"
#include "ui/shell/desk.h"
#include "ui/shell/info_sheets.h"
#include "ui/shell/main_window.h"
#include "ui/shell/top_bar.h"
#include "ui/shell/page_motion.h"
#include "ui/shell/shortcuts.h"
#include "ui/shell/tray.h"
#include "ui/shell/welcome.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QJsonObject>
#include <QLabel>
#include <QSystemTrayIcon>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QShortcut>
#include <QToolButton>
#include <QSignalSpy>
#include <QWindow>
#include <QScopeGuard>
#include <QScrollArea>
#include <QTest>

#include <functional>
#include <memory>

using namespace Qt::StringLiterals;
using namespace radiobox::ui;
using model::Option;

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
        QCoreApplication::processEvents();
    }

    [[nodiscard]] Desk& desk() const { return *window.desk(); }

    template <typename T>
    [[nodiscard]] T* sheet(const QString& name) const
    {
        for (QWidget* w : QApplication::topLevelWidgets()) {
            if (auto* found = qobject_cast<T*>(w); found != nullptr && w->objectName() == name && w->isVisible()) {
                return found;
            }
            if (auto* found = w->findChild<T*>(name); found != nullptr && found->isVisible()) {
                return found;
            }
        }
        return nullptr;
    }

    void press(const QKeySequence& key) const
    {
        QTest::keySequence(const_cast<MainWindow*>(&window), key);
        QCoreApplication::processEvents();
    }
};

} // namespace

class TstUiShell : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        tk::ui::init(*qApp, lookConfig());
        tk::ui::setAnimationsOff(true);
        tk::ui::setTheme(tk::ui::Theme::Dark);
    }

    void cleanup()
    {
        for (QWidget* w : QApplication::topLevelWidgets()) {
            if (auto* sheet = qobject_cast<tk::ui::Sheet*>(w)) {
                sheet->close();
            }
        }
        QCoreApplication::processEvents();
    }

    void welcomeShowsOnce()
    {
        Window w;
        w.options.setValue(Option::WelcomeDone, false);
        WelcomeSheet* welcome = w.desk().openWelcome();
        QVERIFY(welcome != nullptr);
        QCOMPARE(welcome->tastes().size(), 12);
        // Version 1 brings no stations in from other radio apps, and promises nothing in its foot.
        QStringList words;
        for (const QLabel* label : welcome->findChildren<QLabel*>()) {
            if (label->isVisibleTo(welcome)) {
                words << label->text();
            }
        }
        const QString all = words.join(u'\n');
        QVERIFY2(!all.contains(u"Shortwave"_s) && !all.contains(u"Bring them in"_s), qPrintable(all));
        QVERIFY2(!all.contains(u"No account"_s) && !all.contains(u"No ads"_s), qPrintable(all));
        // The desktop's region is chosen, and kept as "the desktop's".
        QCOMPARE(welcome->country()->currentData().toString(), w.options.desktopCountry());
        welcome->tastes().at(0)->click();
        welcome->tastes().at(6)->click();
        welcome->primaryButton()->click();
        QCoreApplication::processEvents();
        QVERIFY(w.options.value(Option::WelcomeDone).toBool());
        QCOMPARE(w.options.value(Option::Tastes).toStringList(), (QStringList{u"pop"_s, u"lofi"_s}));
        QVERIFY(w.options.value(Option::HomeCountry).toString().isEmpty());
        // Seen: never again, unless asked for.
        QVERIFY(w.desk().openWelcome() == nullptr);
        QVERIFY(w.desk().openWelcome(true) != nullptr);
    }

    void notNowClosesTheWelcomeForGood()
    {
        Window w;
        w.options.setValue(Option::WelcomeDone, false);
        WelcomeSheet* welcome = w.desk().openWelcome();
        QVERIFY(welcome != nullptr);
        welcome->tastes().at(1)->click();
        welcome->cancelButton()->click();
        QCoreApplication::processEvents();
        QVERIFY(w.options.value(Option::WelcomeDone).toBool());
        // Not now keeps no answer.
        QVERIFY(w.options.value(Option::Tastes).toStringList().isEmpty());
    }

    // The desktop draws the tray's picture only when it is handed a new one: another accent
    // colour or theme hands it at once, not at the next change of the tooltip.
    void theTrayTakesANewAccentAtOnce()
    {
        Window w;
        w.desk().setTrayAvailable(true);
        QSystemTrayIcon* icon = w.desk().tray()->icon();
        const qint64 before = icon->icon().cacheKey();
        radiobox::ui::setAccent(u"blue"_s);
        QVERIFY(icon->icon().cacheKey() != before);
        const qint64 blue = icon->icon().cacheKey();
        tk::ui::setTheme(tk::ui::Theme::Light);
        QVERIFY(icon->icon().cacheKey() != blue);
        tk::ui::setTheme(tk::ui::Theme::Dark);
        radiobox::ui::setAccent(u"robin"_s);
    }

    void closingGoesToTheTrayWithTheNoteOnce()
    {
        Window w;
        w.desk().setTrayAvailable(true);
        QVERIFY(w.desk().tray() != nullptr);
        QSignalSpy hidden(&w.desk(), &Desk::closedToTray);
        QSignalSpy quit(&w.desk(), &Desk::quitRequested);
        w.window.close();
        QCoreApplication::processEvents();
        tk::ui::Sheet* note = w.desk().closeNote();
        QVERIFY(note != nullptr);
        QVERIFY(note->isVisible());
        QVERIFY(w.window.isVisible());
        bool titled = false;
        for (const QLabel* l : note->findChildren<QLabel*>()) {
            titled = titled || l->text() == u"Radiobox keeps playing"_s;
        }
        QVERIFY(titled);
        note->findChild<QCheckBox*>(u"noteOff"_s)->setChecked(true);
        note->finish(true);
        QCoreApplication::processEvents();
        QCOMPARE(hidden.size(), 1);
        QVERIFY(!w.window.isVisible());
        QCOMPARE(quit.size(), 0);
        QVERIFY(w.options.value(Option::CloseNoteOff).toBool());
        // Back, and closed again: no note this time. Back, the keyboard is in the window, though
        // the part that had it (the note's button) is gone.
        w.desk().raiseWindow();
        QVERIFY(w.window.isVisible());
        QVERIFY(w.window.focusWidget() != nullptr && w.window.focusWidget()->isVisible());
        w.window.close();
        QCoreApplication::processEvents();
        QCOMPARE(hidden.size(), 2);
        QVERIFY(!w.window.isVisible());
    }

    void quitInsteadQuits()
    {
        Window w;
        w.desk().setTrayAvailable(true);
        QSignalSpy quit(&w.desk(), &Desk::quitRequested);
        w.window.close();
        QCoreApplication::processEvents();
        QVERIFY(w.desk().closeNote() != nullptr);
        w.desk().closeNote()->findChild<QPushButton*>(u"quitInstead"_s)->click();
        QCoreApplication::processEvents();
        QCOMPARE(quit.size(), 1);
    }

    void withoutTrayClosingQuits()
    {
        Window w;
        w.desk().setTrayAvailable(false);
        QVERIFY(w.desk().tray() == nullptr);
        QSignalSpy quit(&w.desk(), &Desk::quitRequested);
        w.window.close();
        QCoreApplication::processEvents();
        QCOMPARE(quit.size(), 1);
        QVERIFY(w.desk().closeNote() == nullptr);
    }

    void closeToTrayOffQuits()
    {
        Window w;
        w.desk().setTrayAvailable(true);
        w.options.setValue(Option::CloseToTray, false);
        QSignalSpy quit(&w.desk(), &Desk::quitRequested);
        w.window.close();
        QCoreApplication::processEvents();
        QCOMPARE(quit.size(), 1);
    }

    void secondStartRaisesTheWindow()
    {
        Window w;
        const QString key = u"radiobox-tst-shell-%1"_s.arg(QCoreApplication::applicationPid());
        radiobox::core::SingleInstance first(key);
        QVERIFY(!first.isSecondary());
        QObject::connect(&first, &radiobox::core::SingleInstance::commandReceived, &w.desk(),
                         [&w](const QJsonObject& command) {
                             if (command.value(u"command"_s).toString() == u"activate") {
                                 w.desk().raiseWindow();
                             }
                         });
        w.window.hide();
        QVERIFY(!w.window.isVisible());
        radiobox::core::SingleInstance second(key);
        QVERIFY(second.isSecondary());
        QVERIFY(sendFromASecondStart(second, QJsonObject{{u"command"_s, u"activate"_s}}));
        QTRY_VERIFY(w.window.isVisible());
    }

    void keysComeFromTheTable()
    {
        Window w;
        // One key on the window per binding (Space is the window's own), none twice.
        QStringList set;
        for (const QShortcut* key : w.desk().keys()) {
            set << key->key().toString(QKeySequence::PortableText);
        }
        QStringList table;
        for (const shortcuts::Binding& b : shortcuts::bindings()) {
            if (b.command != shortcuts::Command::PlayOrStop) {
                table << b.key.toString(QKeySequence::PortableText);
            }
        }
        QCOMPARE(set, table);
        QCOMPARE(QSet<QString>(set.begin(), set.end()).size(), set.size());
        // No button keeps a key of its own that the table also sets.
        for (const QAbstractButton* b : w.window.findChildren<QAbstractButton*>()) {
            QVERIFY2(!set.contains(b->shortcut().toString(QKeySequence::PortableText)) || b->shortcut().isEmpty(),
                     qPrintable(b->objectName()));
        }
    }

    void theSheetShowsTheTable()
    {
        Window w;
        auto* sheet = w.desk().openShortcuts();
        QVERIFY(sheet != nullptr);
        int rows = 0;
        for (const shortcuts::Group& g : shortcuts::table()) {
            rows += static_cast<int>(g.lines.size());
        }
        QCOMPARE(sheet->shownRows(), rows);
        // The mock's list, line by line.
        const QList<QPair<QString, QString>> mock{
            {u"Play or stop"_s, u"Space"_s},
            {u"Next favourite, previous favourite"_s, u"Ctrl+Right;Ctrl+Left"_s},
            {u"Favourites 1 to 9"_s, u"Ctrl+1 to Ctrl+9"_s},
            {u"Louder, quieter"_s, u"Ctrl+Up;Ctrl+Down"_s},
            {u"Mute"_s, u"M"_s},
            {u"Record"_s, u"Ctrl+R"_s},
            {u"Equalizer"_s, u"Ctrl+E"_s},
            {u"Now playing"_s, u"Ctrl+L"_s},
            {u"Visualizer full screen"_s, u"F11"_s},
            {u"Small player"_s, u"Ctrl+M"_s},
            {u"Search"_s, u"Ctrl+K"_s},
            {u"Add to Favourites"_s, u"Ctrl+D"_s},
            {u"Add a station"_s, u"Ctrl+N"_s},
            {u"Edit"_s, u"F2"_s},
            {u"Search in History"_s, u"Ctrl+F"_s},
            {u"Back"_s, u"Alt+Left"_s},
            {u"Main menu"_s, u"F10"_s},
            {u"Settings"_s, u"Ctrl+,"_s},
            {u"Keyboard shortcuts"_s, u"Ctrl+/"_s},
            {u"Quit"_s, u"Ctrl+Q"_s},
        };
        QList<QPair<QString, QString>> shown;
        for (const shortcuts::Group& g : shortcuts::table()) {
            for (const shortcuts::Line& l : g.lines) {
                shown << qMakePair(l.text, l.keys);
            }
        }
        QCOMPARE(shown, mock);
        // Each line's keys are the keys its bindings set.
        for (const shortcuts::Group& g : shortcuts::table()) {
            for (const shortcuts::Line& l : g.lines) {
                QVERIFY2(!l.bindings.isEmpty(), qPrintable(l.text));
                if (l.bindings.size() <= 2) {
                    QStringList keys;
                    for (const shortcuts::Binding& b : l.bindings) {
                        keys << b.key.toString(QKeySequence::PortableText);
                    }
                    QCOMPARE(keys.join(u';'), l.keys);
                }
            }
        }
        // The range is one cap with its words.
        bool range = false;
        for (const QWidget* cap : sheet->findChildren<QWidget*>(u"keyCap"_s)) {
            range = range || cap->accessibleName() == u"Ctrl+1 to Ctrl+9"_s;
            QVERIFY(!cap->accessibleName().isEmpty() || !cap->isVisible());
        }
        QVERIFY(range);
    }

    void keysDoWhatTheySay()
    {
        Window w;
        model::FakePlayer* player = w.data.player();
        const model::Stations favourites = w.data.library()->favourites();
        QVERIFY(favourites.size() >= 3);
        w.press(QKeySequence(Qt::CTRL | Qt::Key_3));
        QCOMPARE(player->state().station.id, favourites.at(2).id);
        const int volume = player->state().volume;
        w.press(QKeySequence(Qt::CTRL | Qt::Key_Down));
        QCOMPARE(player->state().volume, volume - 5);
        w.press(QKeySequence(Qt::CTRL | Qt::Key_Up));
        QCOMPARE(player->state().volume, volume);
        const bool muted = player->state().muted;
        w.press(QKeySequence(Qt::Key_M));
        QCOMPARE(player->state().muted, !muted);
        w.press(QKeySequence(Qt::CTRL | Qt::Key_R));
        QVERIFY(player->state().recording);
        w.press(QKeySequence(Qt::CTRL | Qt::Key_R));
        QVERIFY(!player->state().recording);
        w.press(QKeySequence(Qt::CTRL | Qt::Key_Slash));
        QVERIFY(w.sheet<tk::ui::ShortcutSheet>(u"shortcutSheet"_s) != nullptr);
        cleanup();
        w.press(QKeySequence(Qt::CTRL | Qt::Key_Comma));
        QVERIFY(w.sheet<tk::ui::SettingsSheet>(u"settingsSheet"_s) != nullptr);
    }

    void mainMenuSheetsOpen()
    {
        Window w;
        QMenu menu;
        menu.setObjectName(u"testMenu"_s);
        QMenu* main = mainMenu(&menu);
        w.desk().dressMainMenu(main);
        for (const QString& name : {u"about"_s, u"report"_s, u"shortcuts"_s}) {
            QAction* item = menuAction(main, name);
            QVERIFY2(item != nullptr && item->isEnabled(), qPrintable(name));
            item->trigger();
            QCoreApplication::processEvents();
            cleanup();
        }
        QVERIFY(w.sheet<tk::ui::Sheet>(u"aboutSheet"_s) == nullptr);
    }

    // About as in every Ktechpit app: who made it, the product page, Donate, the source, and the
    // other apps with a way to all of them.
    void aboutFollowsTheStudio()
    {
        Window w;
        auto* about = qobject_cast<tk::ui::AboutSheet*>(w.desk().openAbout());
        QVERIFY(about != nullptr);
        QStringList words;
        for (const QLabel* label : about->findChildren<QLabel*>()) {
            words << label->text();
        }
        for (const QAbstractButton* button : about->findChildren<QAbstractButton*>()) {
            words << button->text();
        }
        const QString all = words.join(u'\n');
        for (const QString& wanted : {u"Made by Keshav Bhatt (Ktechpit)."_s, u"Product page"_s, u"Donate"_s,
                                      u"Source code"_s}) {
            QVERIFY2(all.contains(wanted), qPrintable(wanted + u" not in:\n"_s + all));
        }
        Q_EMIT about->allAppsRequested();
        QCoreApplication::processEvents();
        QVERIFY(w.sheet<tk::ui::Sheet>(u"moreAppsSheet"_s) != nullptr);
    }

    void changelogBecomesReleases()
    {
        const QString text = u"# Changelog\n\nIntro.\n\n## [0.2.0] - unreleased\n\nThe second.\n\n### Added\n\n"
                             u"- **Tray**: the radio by the clock\n  keeps playing.\n- A `key` and a [link](https://x).\n\n"
                             u"### Fixed\n\n- One thing.\n\n## [0.1.0] - 2026-12-01\n\n### Added\n\n- First.\n"_s;
        const QList<tk::ui::Release> releases = info::releasesOf(text);
        QCOMPARE(releases.size(), 2);
        QCOMPARE(releases.at(0).version, u"0.2.0"_s);
        QCOMPARE(releases.at(0).intro, u"The second."_s);
        QCOMPARE(releases.at(0).groups.size(), 2);
        QCOMPARE(releases.at(0).groups.at(0).items,
                 (QStringList{u"Tray: the radio by the clock keeps playing."_s, u"A key and a link."_s}));
        QCOMPARE(releases.at(1).groups.at(0).items, QStringList{u"First."_s});
    }

    void reportOpensTheIssueForm()
    {
        const QUrl url = info::reportUrl(u"What happened: it stopped."_s);
        QCOMPARE(url.host(), u"github.com"_s);
        QVERIFY(url.path().endsWith(u"/issues/new"_s));
        QVERIFY(url.query(QUrl::FullyDecoded).contains(u"it stopped"_s));
    }

    // Sheets and confirmations cover the pages only: the rail and the playing bar stay in sight
    // and usable, and going to a place from the rail closes the sheet as a click beside it does.
    void sheetsOpenOverThePages()
    {
        Window w;
        QWidget* host = w.window.sheetHost();
        QVERIFY(host != nullptr);
        const auto openSheet = [host]() -> tk::ui::Sheet* {
            for (tk::ui::Sheet* sheet : host->findChildren<tk::ui::Sheet*>()) {
                if (sheet->isOpen()) {
                    return sheet;
                }
            }
            return nullptr;
        };
        w.window.openSettings();
        QCoreApplication::processEvents();
        QVERIFY(openSheet() != nullptr);
        QVERIFY(!host->geometry().intersects(w.window.rail()->geometry()));
        const QRect bar(w.window.playingBar()->mapTo(&w.window, QPoint(0, 0)), w.window.playingBar()->size());
        QVERIFY(!QRect(host->mapTo(&w.window, QPoint(0, 0)), host->size()).intersects(bar));
        w.window.openPlace(MainWindow::History);
        QCoreApplication::processEvents();
        QVERIFY(openSheet() == nullptr);
        QVERIFY(w.window.historyPage()->isVisible());
        w.window.openAddStation();
        QCoreApplication::processEvents();
        QVERIFY(openSheet() != nullptr);
    }

    // Owner, 2026-12-20: navigation animations. Now playing rises over the page and sinks
    // back; other places fade. The movement is drawn over the page that came, takes no click,
    // and is gone after its time.
    void pagesMove()
    {
        tk::ui::setAnimationsOff(false);
        Window w;
        QVERIFY(QTest::qWaitForWindowExposed(&w.window));
        const auto motion = [&w] { return w.window.findChild<PageMotion*>(u"pageMotion"_s); };
        w.window.openPlace(MainWindow::Favourites);
        QTRY_VERIFY(motion() == nullptr);
        w.window.openPlace(MainWindow::NowPlaying);
        PageMotion* rising = motion();
        QVERIFY(rising != nullptr);
        QVERIFY(rising->testAttribute(Qt::WA_TransparentForMouseEvents));
        QCOMPARE(w.window.currentPlace(), int(MainWindow::NowPlaying));
        // Halfway, the top of the window still shows the page that was under it.
        QTest::qWait(PageMotion::kRiseMs / 3);
        QVERIFY(motion() != nullptr);
        QTRY_VERIFY_WITH_TIMEOUT(motion() == nullptr, 2000);
        // Back: it sinks; a place from the rail: a fade.
        w.window.openPlace(MainWindow::History);
        QVERIFY(motion() != nullptr);
        QTRY_VERIFY_WITH_TIMEOUT(motion() == nullptr, 2000);
        // Turned off on the desktop: nothing drawn.
        tk::ui::setAnimationsOff(true);
        w.window.openPlace(MainWindow::Favourites);
        QVERIFY(motion() == nullptr);
    }

    // New folder's Make folder is grey with its reason under it until a name is typed.
    // A toast shown on one place stays within the pointer's reach on the next: the page that
    // comes is raised in the stack, and the toast's Undo must not be drawn but unreachable.
    void aToastStaysReachableOverTheNextPlace()
    {
        Window w;
        w.window.openPlace(MainWindow::NowPlaying);
        bool undone = false;
        tk::ui::Toast* shown = w.window.toast(u"Removed Jazz Cellar from Favourites."_s, u"Undo"_s, [&undone] { undone = true; });
        w.window.openPlace(MainWindow::Favourites);
        QCoreApplication::processEvents();
        QPushButton* undo = shown->actionButton();
        QVERIFY(undo->isVisible());
        const QPoint middle = undo->mapTo(&w.window, undo->rect().center());
        QCOMPARE(w.window.childAt(middle), undo);
        // Clicked where it is drawn, through the window as the desktop's pointer is.
        QTest::mouseClick(w.window.windowHandle(), Qt::LeftButton, {}, middle);
        QVERIFY(undone);
    }

    void newFolderSaysWhyItIsGrey()
    {
        Window w;
        w.window.openPlace(MainWindow::Favourites);
        Q_EMIT w.window.favouritesPage()->newFolderRequested();
        QCoreApplication::processEvents();
        tk::ui::Sheet* sheet = nullptr;
        for (tk::ui::Sheet* s : w.window.sheetHost()->findChildren<tk::ui::Sheet*>()) {
            sheet = s->isOpen() ? s : sheet;
        }
        QVERIFY(sheet != nullptr);
        QVERIFY(!sheet->primaryButton()->isEnabled());
        QVERIFY2(tk::ui::testing::greyMainButtonsWithoutReason(sheet).isEmpty(),
                 qPrintable(tk::ui::testing::greyMainButtonsWithoutReason(sheet).join(u'\n')));
        auto* name = sheet->findChild<QLineEdit*>();
        QVERIFY(name != nullptr);
        QVERIFY(name->hasFocus());
        QTest::keyClicks(name, u"Work"_s);
        QVERIFY(sheet->primaryButton()->isEnabled());
    }

    // The keyboard starts on the place shown, not on the playing bar's heart: a station that
    // fails hides the heart, and its focus went on to the rail with a ring nobody asked for.
    void theKeyboardStartsOnThePlace()
    {
        Window w;
        w.window.activateWindow();
        QCoreApplication::processEvents();
        const QWidget* focus = w.window.focusWidget();
        QVERIFY(focus != nullptr);
        QVERIFY2(focus == w.window.page(MainWindow::Home), focus->metaObject()->className());
    }

    // A press on a toast's Undo leaves the keyboard where it was: the toast going away with it
    // passed it on as Tab does, and a focus ring lit up on a card nobody chose.
    void aToastPressLeavesTheKeyboardWhereItWas()
    {
        Window w;
        w.window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w.window));
        QWidget* place = w.window.page(MainWindow::Home);
        place->setFocus(Qt::MouseFocusReason);
        bool undone = false;
        tk::ui::Toast* shown = w.window.toast(u"Removed Jazz from Favourites."_s, u"Undo"_s, [&undone] { undone = true; });
        QVERIFY(shown != nullptr);
        QPushButton* undo = shown->actionButton();
        QVERIFY(undo != nullptr);
        const QPointer<tk::ui::Toast> alive(shown);
        QVERIFY(QTest::qWaitFor([undo] { return undo->isVisible(); }, 2000));
        QTest::mouseClick(undo, Qt::LeftButton);
        QVERIFY(undone);
        QTRY_VERIFY(alive.isNull());
        QCOMPARE(w.window.focusWidget(), place);
        QVERIFY(!w.window.testAttribute(Qt::WA_KeyboardFocusChange));
    }

    // Ctrl+R before a station plays says why nothing is recorded.
    void recordKeyBeforeTheStationPlaysSaysWhy()
    {
        Window w;
        const auto shown = [&w] {
            QStringList out;
            for (const tk::ui::Toast* toast : w.window.findChildren<tk::ui::Toast*>()) {
                if (toast->isVisible()) {
                    out << toast->text();
                }
            }
            return out;
        };
        model::PlayingState state;
        state.phase = model::PlayingState::Phase::Connecting;
        state.station = model::FakeData::station(u"jazz"_s);
        w.data.player()->setState(state);
        w.desk().run(shortcuts::Command::Record);
        QCoreApplication::processEvents();
        QVERIFY(!w.data.player()->state().recording);
        QVERIFY2(shown().contains(u"Recording can start once the station plays."_s), qPrintable(shown().join(u", ")));
        state.phase = model::PlayingState::Phase::Playing;
        w.data.player()->setState(state);
        w.desk().run(shortcuts::Command::Record);
        QVERIFY(w.data.player()->state().recording);
    }

    // Next and Previous favourite, and Ctrl+1 to Ctrl+9, did nothing and said nothing without
    // the favourites they step through: the buttons are grey with the reason, the keys say it.
    // The speaker beside the volume draws the level (owner, 2026-12-21).
    void theSpeakerShowsTheLevel()
    {
        Window w;
        w.window.resize(1280, 800);
        auto* mute = w.window.findChild<QAbstractButton*>(u"muteButton"_s);
        QVERIFY(mute != nullptr);
        const auto glyph = [mute] { return mute->property("glyph").toString(); };
        const QList<std::pair<int, QString>> levels = {
            {0, u"volume-x"_s}, {20, u"volume"_s}, {33, u"volume"_s}, {50, u"volume-1"_s}, {85, u"volume-2"_s}};
        for (const auto& [volume, expected] : levels) {
            w.data.player()->setVolume(volume);
            QCoreApplication::processEvents();
            QCOMPARE(glyph(), expected);
        }
        w.data.player()->setMuted(true);
        QCoreApplication::processEvents();
        QCOMPARE(glyph(), u"volume-x"_s);
        QCOMPARE(mute->accessibleName(), u"Sound on"_s);
        w.data.player()->setMuted(false);
        QCoreApplication::processEvents();
        QCOMPARE(glyph(), u"volume-2"_s);
        QCOMPARE(mute->accessibleName(), u"Mute"_s);
    }

    // Now playing is easy to find: a click anywhere on the bar where no control is opens it,
    // and closes it again (owner, 2026-12-21). A control keeps its own click.
    void aClickOnTheBarOpensNowPlaying()
    {
        Window w;
        w.window.openPlace(MainWindow::Home);
        auto* bar = w.window.findChild<PlayingBar*>(u"playingBar"_s);
        QVERIFY(bar != nullptr);
        // A point on the middle line of the bar with no control under it.
        QPoint empty(-1, -1);
        QPoint name(-1, -1);
        for (int x = bar->width() / 4; x < bar->width() / 2 && empty.x() < 0; ++x) {
            const QWidget* under = bar->childAt(x, bar->height() / 2);
            if (under == nullptr || qstrcmp(under->metaObject()->className(), "QWidget") == 0) {
                empty = QPoint(x, bar->height() / 2);
            }
        }
        for (int x = 0; x < bar->width() / 3 && name.x() < 0; ++x) {
            const QWidget* under = bar->childAt(x, bar->height() / 2 - tk::ui::scaled(6));
            if (under != nullptr && qstrcmp(under->metaObject()->className(), "radiobox::ui::Line") == 0) {
                name = QPoint(x, bar->height() / 2 - tk::ui::scaled(6));
            }
        }
        QVERIFY2(empty.x() >= 0, "no empty spot on the playing bar");
        QVERIFY2(name.x() >= 0, "the station's name is not on the playing bar");
        QVERIFY(!bar->toolTip().isEmpty());

        // Through the window, as a real click comes: to the part under the pointer first.
        QWindow* window = w.window.windowHandle();
        const auto click = [&](QPoint at, Qt::MouseButton button = Qt::LeftButton) {
            QTest::mouseClick(window, button, {}, bar->mapTo(&w.window, at));
            // Apart enough that the next click is not taken as the second half of a double one.
            QTest::qWait(QApplication::doubleClickInterval() + 50);
        };
        click(empty);
        QTRY_COMPARE(w.window.currentPlace(), int(MainWindow::NowPlaying));
        click(empty);
        QTRY_COMPARE(w.window.currentPlace(), int(MainWindow::Home));
        click(name);
        QTRY_COMPARE(w.window.currentPlace(), int(MainWindow::NowPlaying));
        click(name);
        QTRY_COMPARE(w.window.currentPlace(), int(MainWindow::Home));

        // A double click opens it once: it does not open and close again.
        QSignalSpy asked(bar, &PlayingBar::nowPlayingRequested);
        QTest::mouseDClick(window, Qt::LeftButton, {}, bar->mapTo(&w.window, empty));
        QTest::qWait(QApplication::doubleClickInterval() + 50);
        QCOMPARE(asked.count(), 1);
        QCOMPARE(w.window.currentPlace(), int(MainWindow::NowPlaying));
        w.window.openPlace(MainWindow::Home);

        // The right button, and a click on a control, leave it alone.
        click(empty, Qt::RightButton);
        auto* mute = bar->findChild<QAbstractButton*>(u"muteButton"_s);
        QVERIFY(mute != nullptr);
        click(mute->mapTo(bar, mute->rect().center()));
        QVERIFY(w.data.player()->state().muted);
        QCOMPARE(asked.count(), 1);
        QCOMPARE(w.window.currentPlace(), int(MainWindow::Home));
    }

    // A click on a part that a narrower window then folds away passes the focus on by itself:
    // no ring may show anywhere, with no key pressed (owner, 2026-12-21: a ring on the rail).
    void noRingWithoutTheKeyboard()
    {
        Window w;
        w.window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w.window));
        w.window.openPlace(MainWindow::NowPlaying);
        QCoreApplication::processEvents();
        auto* choice = w.window.findChild<QWidget*>(u"visualizerChoice"_s);
        QVERIFY(choice != nullptr && choice->isVisible());
        QWindow* window = w.window.windowHandle();
        QTest::mouseClick(window, Qt::LeftButton, {}, choice->mapTo(&w.window, choice->rect().center()));
        QCoreApplication::processEvents();
        for (int i = 0; i < 3; ++i) {
            w.window.resize(760, 560);
            QCoreApplication::processEvents();
        }
        QTRY_VERIFY(!choice->isVisible());
        QWidget* focused = QApplication::focusWidget();
        QVERIFY2(focused == nullptr || !tk::ui::showsFocusRing(focused),
                 qPrintable(u"a ring on %1 with no key pressed"_s.arg(focused != nullptr ? focused->objectName() : QString())));

        // Esc leaves Now playing: the part clicked there goes with it, and the focus Qt passes on
        // (the rail's Home, the owner's report) shows no ring, since Esc moves no focus.
        w.window.resize(1280, 800);
        w.window.openPlace(MainWindow::NowPlaying);
        QTRY_VERIFY(choice->isVisible());
        QTest::mouseClick(window, Qt::LeftButton, {}, choice->mapTo(&w.window, choice->rect().center()));
        QCoreApplication::processEvents();
        QTRY_VERIFY(choice->isAncestorOf(QApplication::focusWidget()) || choice->hasFocus());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(w.window.currentPlace() != MainWindow::NowPlaying);
        QTRY_VERIFY(!choice->isVisible());
        focused = QApplication::focusWidget();
        QVERIFY2(focused == nullptr || !tk::ui::showsFocusRing(focused),
                 qPrintable(u"a ring on %1 after Esc"_s.arg(focused != nullptr ? focused->objectName() : QString())));
    }

    void steppingWithoutFavouritesSaysWhy()
    {
        Window w;
        const auto shown = [&w] {
            QStringList out;
            for (const tk::ui::Toast* toast : w.window.findChildren<tk::ui::Toast*>()) {
                if (toast->isVisible()) {
                    out << toast->text();
                }
            }
            return out;
        };
        model::PlayingState state;
        state.phase = model::PlayingState::Phase::Stopped;
        state.station = model::FakeData::station(u"jazz"_s);
        w.data.player()->setState(state);
        auto* next = w.window.playingBar()->findChild<QToolButton*>(u"nextFavourite"_s);
        auto* previous = w.window.playingBar()->findChild<QToolButton*>(u"previousFavourite"_s);
        QVERIFY(next != nullptr && previous != nullptr);
        QVERIFY(next->isEnabled());
        // Ctrl+9 with fewer than nine.
        const model::Stations all = w.data.library()->favourites();
        for (qsizetype i = 3; i < all.size(); ++i) {
            w.data.library()->setFavourite(all.at(i), false);
        }
        const int kept = w.data.library()->favouriteCount({});
        QVERIFY(kept > 0 && kept < 9);
        w.desk().run(shortcuts::Command::Preset, 8);
        QCoreApplication::processEvents();
        QVERIFY2(shown().contains(u"There is no favourite number 9: Ctrl+1 to Ctrl+%1 play the ones kept."_s.arg(kept)),
                 qPrintable(shown().join(u", ")));
        // Each names the station it plays, round the list.
        const model::Stations left = w.data.library()->favourites();
        const qsizetype at = model::favouriteStep(left, state.station.id, 1);
        QVERIFY(at >= 0);
        QVERIFY2(next->toolTip().contains(u"Next favourite: "_s + left.at(at).name), qPrintable(next->toolTip()));
        QVERIFY2(previous->toolTip().contains(u"Previous favourite: "_s +
                                              left.at(model::favouriteStep(left, state.station.id, -1)).name),
                 qPrintable(previous->toolTip()));
        w.data.library()->clear();
        QCoreApplication::processEvents();
        QVERIFY(!next->isEnabled());
        QVERIFY(!previous->isEnabled());
        QVERIFY(next->toolTip().startsWith(u"Next favourite, once you keep one"_s));
        QVERIFY(previous->toolTip().startsWith(u"Previous favourite, once you keep one"_s));
        w.desk().run(shortcuts::Command::NextFavourite);
        QCoreApplication::processEvents();
        QVERIFY2(shown().contains(u"Keep stations with their heart to step through them."_s),
                 qPrintable(shown().join(u", ")));
    }

    static QString nameOf(const QWidget* w)
    {
        QString words = w->accessibleName();
        if (words.isEmpty()) {
            words = w->property("text").toString();
        }
        if (words.isEmpty()) {
            words = w->property("placeholderText").toString();
        }
        return (words.isEmpty() ? w->objectName() : words) + u" ["_s + QString::fromLatin1(w->metaObject()->className()) +
               u']';
    }

    /// The stops Tab makes from the keyboard's place round the sheet or panel it is in, and back.
    static QList<QWidget*> tabStops(QWidget* holder)
    {
        QWidget* start = QApplication::focusWidget();
        QList<QWidget*> stops;
        if (start == nullptr || !holder->isAncestorOf(start)) {
            return stops;
        }
        stops << start;
        for (QWidget* at = start->nextInFocusChain(); at != start && stops.size() < 200; at = at->nextInFocusChain()) {
            if ((at->focusPolicy() & Qt::TabFocus) != 0 && holder->isAncestorOf(at) && at->isVisible() &&
                at->isEnabled() && at->focusProxy() == nullptr) {
                stops << at;
            }
        }
        return stops;
    }

    /// Where Tab goes up the sheet or panel: a stop wholly above the one before, past the first
    /// turn back to the top (Tab goes round).
    static QStringList tabsBack(QWidget* holder)
    {
        const QList<QWidget*> stops = tabStops(holder);
        QStringList back;
        int turns = 0;
        for (qsizetype i = 1; i < stops.size(); ++i) {
            const QRect was(stops.at(i - 1)->mapToGlobal(QPoint(0, 0)), stops.at(i - 1)->size());
            const QRect now(stops.at(i)->mapToGlobal(QPoint(0, 0)), stops.at(i)->size());
            if (now.bottom() < was.top() && ++turns > 1) {
                back << nameOf(stops.at(i - 1)) + u" -> "_s + nameOf(stops.at(i));
            }
        }
        if (stops.size() < 2) {
            back << u"no stops: "_s + QString::number(stops.size());
        }
        return back;
    }

    // Tab reads every sheet and panel from the top down, as a person does.
    // At the narrowest window, with long names, no place is wider than its window: nothing can
    // be scrolled sideways and no button meets the edge (owner, 2026-12-20, Now playing).
    // Every drop-down opens as the design system's menu, never Qt's plain list (owner,
    // 2026-12-20: the visualizer list in a narrow Now playing was a bare list).
    void everyDropDownOpensAsAMenu()
    {
        Window w;
        w.window.resize(760, 560);
        const auto plain = [](const QComboBox* list) {
            // Qt's own delegates are QComboMenuDelegate and QComboBoxDelegate.
            return QByteArray(list->itemDelegate()->metaObject()->className()).startsWith("QCombo");
        };
        for (const MainWindow::Place place : {MainWindow::Home, MainWindow::Browse, MainWindow::Favourites,
                                              MainWindow::History, MainWindow::Recordings, MainWindow::NowPlaying}) {
            w.window.openPlace(place);
            QCoreApplication::processEvents();
            for (const QComboBox* list : w.window.findChildren<QComboBox*>()) {
                QVERIFY2(!plain(list), qPrintable(u"place %1: %2"_s.arg(place).arg(list->objectName())));
            }
        }
    }

    void noPlaceScrollsSideways()
    {
        Window w;
        model::PlayingState state;
        state.phase = model::PlayingState::Phase::Playing;
        state.station = model::FakeData::station(u"jazz"_s);
        state.station.name = u"Jazz Cellar Late Night Sessions, Live from the Left Bank of the River"_s;
        state.song.title = u"Blue Hour in Lyon (Live at the Cellar, Second Set, Remastered for the Radio)"_s;
        state.song.artist = u"Camille Darcy Trio with the Orchestre National de Lyon and Friends"_s;
        w.data.player()->setState(state);
        const auto back = qScopeGuard([] {
            tk::ui::setTextSize(1.0);
            QCoreApplication::processEvents();
        });
        for (const qreal size : {1.0, 1.1, 1.25, 1.5}) {
        tk::ui::setTextSize(size);
        QCoreApplication::processEvents();
        // Twice: a wide window passes through the narrow form on its way down.
        w.window.resize(w.window.minimumSizeHint().width(), 640);
        QCoreApplication::processEvents();
        w.window.resize(w.window.minimumSizeHint().width(), 640);
        for (const MainWindow::Place place : {MainWindow::Home, MainWindow::Browse, MainWindow::Favourites,
                                              MainWindow::History, MainWindow::Recordings, MainWindow::NowPlaying}) {
            w.window.openPlace(place);
            for (int i = 0; i < 5; ++i) {
                QCoreApplication::processEvents();
            }
            // Dragged as narrow as it goes, a step at a time, as a hand does.
            for (int i = 0; i < 3; ++i) {
                w.window.resize(300, 640);
                QCoreApplication::processEvents();
            }
            // The places themselves; a strip of folders scrolls sideways on purpose.
            for (const Page* area : w.window.findChildren<Page*>()) {
                if (!area->isVisible() || area->widget() == nullptr) {
                    continue;
                }
                QVERIFY2(area->widget()->width() <= area->viewport()->width(),
                         qPrintable(u"size %6, place %1: %2 is %3 px wide in %4 px (window %5)"_s.arg(place)
                                        .arg(area->objectName())
                                        .arg(area->widget()->width())
                                        .arg(area->viewport()->width())
                                        .arg(w.window.width())
                                        .arg(size)));
            }
        }
        }
    }

    void everySheetTabsFromTheTop()
    {
        Window w;
        model::PlayingState state;
        state.phase = model::PlayingState::Phase::Playing;
        state.station = model::FakeData::station(u"jazz"_s);
        w.data.player()->setState(state);
        QCoreApplication::processEvents();
        const auto check = [](const QString& what, QWidget* holder) {
            QVERIFY2(holder != nullptr, qPrintable(what));
            QCoreApplication::processEvents();
            const QStringList back = tabsBack(holder);
            QVERIFY2(back.isEmpty(), qPrintable(what + u": "_s + back.join(u"; "_s)));
        };
        const auto sheetOf = [] {
            QWidget* at = QApplication::focusWidget();
            while (at != nullptr && qobject_cast<tk::ui::Sheet*>(at) == nullptr && !at->isWindow()) {
                at = at->parentWidget();
            }
            return at;
        };
        const auto closeIt = [](QWidget* holder) {
            if (holder != nullptr) {
                QTest::keyClick(QApplication::focusWidget(), Qt::Key_Escape);
                QCoreApplication::processEvents();
            }
        };
        player::PlayerScreens& screens = *w.window.playerScreens();
        w.window.openAddStation();
        check(u"Add a station"_s, sheetOf());
        closeIt(sheetOf());
        w.window.openEditStation(state.station);
        check(u"Edit station"_s, sheetOf());
        closeIt(sheetOf());
        w.window.openImport();
        check(u"Import"_s, sheetOf());
        closeIt(sheetOf());
        w.window.openExport();
        check(u"Export"_s, sheetOf());
        closeIt(sheetOf());
        w.tools.setEqualizerOn(true);
        check(u"Equalizer"_s, screens.openEqualizer());
        closeIt(screens.equalizer());
        screens.openAlarm(state.station);
        check(u"Alarm"_s, sheetOf());
        closeIt(sheetOf());
        screens.openSleepTime();
        check(u"Sleep time"_s, sheetOf());
        closeIt(sheetOf());
        w.desk().openWelcome(true);
        check(u"Welcome"_s, sheetOf());
        closeIt(sheetOf());
        player::SmallPlayer* small = screens.openSmallPlayer();
        QVERIFY(small != nullptr);
        small->activateWindow();
        QCoreApplication::processEvents();
        if (QApplication::focusWidget() == nullptr || !small->isAncestorOf(QApplication::focusWidget())) {
            for (QWidget* each : small->findChildren<QWidget*>()) {
                if ((each->focusPolicy() & Qt::TabFocus) != 0 && each->isVisible()) {
                    each->setFocus(Qt::TabFocusReason);
                    break;
                }
            }
        }
        check(u"Small player"_s, small);
        small->close();
        // Settings is the shared sheet: its pages are a column beside their contents, read one
        // column after the other, which this measure would count as going back.
    }

    // A search with no letter or digit has nothing to look for: it is not a list of every station.
    void aSearchWithoutWordsSearchesNothing()
    {
        Window w;
        w.window.openPlace(MainWindow::Browse);
        Q_EMIT w.window.topBar()->searchChanged(u"-"_s);
        QCOMPARE(w.window.currentPlace(), int(MainWindow::Browse));
        Q_EMIT w.window.topBar()->searchChanged(u"rock"_s);
        QCOMPARE(w.window.currentPlace(), int(MainWindow::Results));
        Q_EMIT w.window.topBar()->searchChanged(u"*"_s);
        QCOMPARE(w.window.currentPlace(), int(MainWindow::Browse));
        Q_EMIT w.window.topBar()->searchChanged(u"100%"_s);
        QCOMPARE(w.window.currentPlace(), int(MainWindow::Results));
    }

    // Ctrl+D and F2 work on the station in the bar; with none there they say so, not nothing.
    void stationKeysWithNoStationSayWhy()
    {
        Window w;
        const auto shown = [&w] {
            QStringList out;
            for (const tk::ui::Toast* toast : w.window.findChildren<tk::ui::Toast*>()) {
                if (toast->isVisible()) {
                    out << toast->text();
                }
            }
            return out;
        };
        w.data.player()->setState(model::PlayingState{});
        QVERIFY(!w.data.player()->state().hasStation());
        w.desk().run(shortcuts::Command::AddToFavourites);
        QCoreApplication::processEvents();
        QVERIFY2(shown().contains(u"Play a station to keep it in Favourites."_s), qPrintable(shown().join(u", ")));
        w.desk().run(shortcuts::Command::Edit);
        QCoreApplication::processEvents();
        QVERIFY2(shown().contains(u"Play a station to edit it."_s), qPrintable(shown().join(u", ")));
    }

    // Never show this station says what it did, and Undo shows it again.
    void hidingAStationSaysSoAndCanBeUndone()
    {
        Window w;
        const model::Station gold = model::FakeData::station(u"gold"_s);
        QMenu* menu = w.window.openStationMenu(gold, nullptr, QPoint(100, 100));
        QVERIFY(menu != nullptr);
        QAction* hide = menuAction(menu, u"hide"_s);
        QVERIFY(hide != nullptr);
        hide->trigger();
        menu->close();
        QCoreApplication::processEvents();
        tk::ui::Toast* shown = nullptr;
        for (tk::ui::Toast* toast : w.window.findChildren<tk::ui::Toast*>()) {
            if (toast->isVisible()) {
                shown = toast;
            }
        }
        QVERIFY(shown != nullptr);
        QCOMPARE(shown->text(), u"Hid %1 from Home, Browse and search."_s.arg(gold.name));
        QSignalSpy again(&w.options, &model::Options::hiddenStationsChanged);
        QAbstractButton* undo = nullptr;
        for (QAbstractButton* b : shown->findChildren<QAbstractButton*>()) {
            if (b->text() == u"Undo"_s) {
                undo = b;
            }
        }
        QVERIFY(undo != nullptr);
        undo->click();
        QCOMPARE(again.count(), 1);
    }

    // Copy station address says it copied, as Copy song does.
    void copyingAnAddressSaysSo()
    {
        Window w;
        const model::Station gold = model::FakeData::station(u"gold"_s);
        QMenu* menu = w.window.openStationMenu(gold, nullptr, QPoint(100, 100));
        QVERIFY(menu != nullptr);
        menuAction(menu, u"copyAddress"_s)->trigger();
        menu->close();
        QCoreApplication::processEvents();
        QCOMPARE(QGuiApplication::clipboard()->text(), gold.address);
        QStringList shown;
        for (tk::ui::Toast* toast : w.window.findChildren<tk::ui::Toast*>()) {
            if (toast->isVisible()) {
                shown << toast->text();
            }
        }
        QVERIFY2(shown.contains(u"Copied the address of %1."_s.arg(gold.name)), qPrintable(shown.join(u", ")));
    }

    // Record is in a station's menu only for the station that plays, and it works.
    void stationMenuRecordsOnlyThePlayingStation()
    {
        Window w;
        const model::Station gold = model::FakeData::station(u"gold"_s);
        model::PlayingState state;
        state.phase = model::PlayingState::Phase::Playing;
        state.station = model::FakeData::station(u"jazz"_s);
        w.data.player()->setState(state);
        QMenu* other = w.window.openStationMenu(gold, nullptr, QPoint(100, 100));
        QVERIFY(other != nullptr);
        QVERIFY(menuAction(other, u"record"_s) == nullptr);
        other->close();
        QMenu* menu = w.window.openStationMenu(state.station, nullptr, QPoint(100, 100));
        QAction* record = menuAction(menu, u"record"_s);
        QVERIFY(record != nullptr);
        QCOMPARE(record->text(), u"Record"_s);
        record->trigger();
        QVERIFY(w.data.player()->state().recording);
        menu->close();
        menu = w.window.openStationMenu(state.station, nullptr, QPoint(100, 100));
        record = menuAction(menu, u"record"_s);
        QVERIFY(record != nullptr);
        QCOMPARE(record->text(), u"Stop recording"_s);
        menu->close();
    }

    // Move to a folder in a favourite's menu opens the list of folders.
    void moveToAFolderOpensTheFolders()
    {
        Window w;
        w.window.openPlace(MainWindow::Favourites);
        w.window.favouritesPage()->setView(FavouritesPage::View::List);
        QCoreApplication::processEvents();
        StationRow* row = w.window.favouritesPage()->row(1);
        QVERIFY(row != nullptr);
        QMenu* menu = w.window.openFavouriteMenu(row->station(), row->moreButton(), {});
        QAction* folder = menuAction(menu, u"folder"_s);
        QVERIFY(folder != nullptr);
        // Offscreen, the closing menu's window takes the focus with it and closes every popup;
        // a desktop does not. The item is kept past its menu to fire once that is over.
        folder->setParent(&w.window);
        menu->close();
        QCoreApplication::processEvents();
        folder->trigger();
        QCoreApplication::processEvents();
        QMenu* folders = nullptr;
        for (QWidget* top : QApplication::topLevelWidgets()) {
            if (top->objectName() == u"folderMenu" && top->isVisible()) {
                folders = qobject_cast<QMenu*>(top);
            }
        }
        QVERIFY(folders != nullptr);
        folders->close();
    }

    // A menu opened by a right press or the keys, with no button under it, opens its list of
    // folders where it stood, not wherever the pointer is (it came up in the window's corner).
    void theFoldersOpenWhereTheMenuStood()
    {
        Window w;
        w.window.resize(1024, 640);
        w.window.openPlace(MainWindow::Favourites);
        w.window.favouritesPage()->setView(FavouritesPage::View::List);
        QCoreApplication::processEvents();
        StationRow* row = w.window.favouritesPage()->row(1);
        QVERIFY(row != nullptr);
        const QPoint at = row->mapToGlobal(QPoint(row->width() / 2, row->height() / 2));
        QCursor::setPos(w.window.mapToGlobal(QPoint(2, 2)));
        QMenu* menu = w.window.openFavouriteMenu(row->station(), nullptr, at);
        QAction* folder = menuAction(menu, u"folder"_s);
        QVERIFY(folder != nullptr);
        folder->setParent(&w.window);
        menu->close();
        QCoreApplication::processEvents();
        folder->trigger();
        QCoreApplication::processEvents();
        QMenu* folders = nullptr;
        for (QWidget* top : QApplication::topLevelWidgets()) {
            if (top->objectName() == u"folderMenu" && top->isVisible()) {
                folders = qobject_cast<QMenu*>(top);
            }
        }
        QVERIFY(folders != nullptr);
        const QPoint off = folders->geometry().topLeft() - at;
        QVERIFY2(off.manhattanLength() < 80, qPrintable(u"%1,%2 from %3,%4"_s.arg(folders->x()).arg(folders->y()).arg(at.x()).arg(at.y())));
        folders->close();
    }

    // The rail's Settings, clicked, shows no focus ring when its sheet closes, by Esc or by its
    // Close button (owner, 2026-12-21).
    void settingsClosedLeavesNoRingOnTheRail()
    {
        Window w;
        QAbstractButton* button = nullptr;
        for (QAbstractButton* each : w.window.rail()->findChildren<QAbstractButton*>()) {
            if (each->accessibleName() == u"Settings"_s) {
                button = each;
            }
        }
        QVERIFY(button != nullptr);
        for (const bool byKey : {true, false}) {
            QTest::mouseClick(button, Qt::LeftButton);
            auto* sheet = w.window.findChild<tk::ui::SettingsSheet*>();
            QTRY_VERIFY(sheet != nullptr && sheet->isOpen());
            QTest::keyClicks(sheet->searchField(), u"so"_s);
            sheet->searchField()->clear();
            if (byKey) {
                QTest::keyClick(QApplication::focusWidget(), Qt::Key_Escape);
            } else {
                QTest::mouseClick(sheet->closeButton(), Qt::LeftButton);
            }
            QTRY_VERIFY(!sheet->isOpen());
            QTRY_VERIFY(button->hasFocus());
            QVERIFY2(!tk::ui::showsFocusRing(button), byKey ? "a ring after Esc" : "a ring after Close");
            delete sheet;
        }
    }

    // Settings opens with its search field taken, not the first page's first control.
    void settingsOpensOnItsSearch()
    {
        Window w;
        tk::ui::SettingsSheet* sheet = w.desk().openSettings(0);
        QVERIFY(sheet != nullptr);
        QVERIFY(sheet->searchField()->hasFocus());
        sheet->close();
    }

    // Every sheet closes by Escape and by its Close button, leaves nothing over the window, and
    // gives the keyboard back to the window. Over Now playing, Escape closes the sheet alone, not
    // the page behind it too (owner, 2026-12-21: Esc on What's new also left Now playing).
    void everySheetClosesByEscapeAndByItsButton()
    {
        Window w;
        Desk::Hooks hooks;
        hooks.changelog = u"# Changelog\n\n## [0.1.0]\n\n- The first version.\n"_s;
        w.desk().setHooks(hooks);
        player::PlayerScreens* screens = w.window.playerScreens();
        const QList<std::pair<QString, std::function<tk::ui::Sheet*()>>> doors{
            {u"Settings"_s, [&w] { return w.desk().openSettings(0); }},
            {u"Keyboard shortcuts"_s, [&w] { return w.desk().openShortcuts(); }},
            {u"What's new"_s, [&w] { return w.desk().openWhatsNew(); }},
            {u"Report a problem"_s, [&w] { return w.desk().openReport(); }},
            {u"More apps"_s, [&w] { return w.desk().openMoreApps(); }},
            {u"About"_s, [&w] { return w.desk().openAbout(); }},
            {u"Welcome"_s, [&w] { return w.desk().openWelcome(true); }},
            {u"Sleep time"_s, [screens] { return screens->openSleepTime(); }},
            {u"Alarm"_s, [screens] { return screens->openAlarm(); }},
        };
        const auto openSheets = [&w] {
            int open = 0;
            for (const tk::ui::Sheet* sheet : w.window.findChildren<tk::ui::Sheet*>()) {
                open += sheet->isVisible() ? 1 : 0;
            }
            return open;
        };
        for (const bool overNowPlaying : {false, true}) {
          if (overNowPlaying) {
              w.window.openPlace(MainWindow::NowPlaying);
              QCoreApplication::processEvents();
              QCOMPARE(w.window.currentPlace(), int(MainWindow::NowPlaying));
          }
          for (const auto& [name, open] : doors) {
            for (const bool byKey : {true, false}) {
                tk::ui::Sheet* opened = open();
                if (opened == nullptr) {
                    QFAIL(qPrintable(name + u": no sheet"_s));
                }
                const QPointer<tk::ui::Sheet> sheet(opened);
                QCoreApplication::processEvents();
                QVERIFY2(opened->isVisible(), qPrintable(name));
                QWidget* focus = QApplication::focusWidget();
                if (focus == nullptr || !opened->isAncestorOf(focus)) {
                    QFAIL(qPrintable(name + u": the keyboard is not in it"_s));
                }
                if (byKey) {
                    // Through the window, as a key press arrives: a window-wide shortcut sees it.
                    QTest::keyClick(w.window.windowHandle(), Qt::Key_Escape);
                } else {
                    QTest::mouseClick(opened->closeButton(), Qt::LeftButton);
                }
                // A button's shortcut clicks it a moment later (Now playing's Back): wait for it.
                QTest::qWait(overNowPlaying ? 250 : 10);
                if (overNowPlaying) {
                    QVERIFY2(w.window.currentPlace() == MainWindow::NowPlaying,
                             qPrintable(name + u": Now playing closed with the sheet"_s));
                }
                const tk::ui::Sheet* still = sheet.data();
                QVERIFY2(still == nullptr || !still->isVisible(),
                         qPrintable(name + (byKey ? u": Escape"_s : u": Close"_s) + u" left it open"_s));
                QCOMPARE(openSheets(), 0);
                const QWidget* back = QApplication::focusWidget();
                QVERIFY2(back != nullptr && w.window.isAncestorOf(back) && back->isVisible(),
                         qPrintable(name + u": the keyboard is lost after it closes: "_s +
                                    (back == nullptr ? u"nowhere"_s
                                                     : QString::fromLatin1(back->metaObject()->className()) + u' ' +
                                                           back->objectName() + u' ' +
                                                           QString::fromLatin1(back->parentWidget()->metaObject()->className()))));
            }
          }
        }
    }

    // Over Now playing, Esc closes only what is on top: a menu, the equalizer, the search
    // field's text; then, with nothing on top, it goes back (owner, 2026-12-21).
    void escOverNowPlayingClosesOnlyWhatIsOnTop()
    {
        Window w;
        w.window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w.window));
        w.window.openPlace(MainWindow::Home);
        w.window.openPlace(MainWindow::NowPlaying);
        QCoreApplication::processEvents();
        const auto stillThere = [&w](const QString& what) {
            QTest::qWait(250);
            QVERIFY2(w.window.currentPlace() == MainWindow::NowPlaying,
                     qPrintable(what + u": Now playing closed too"_s));
        };

        QMenu* menu = w.window.openMainMenu();
        QVERIFY(menu != nullptr);
        QTRY_VERIFY(menu->isVisible());
        QTest::keyClick(menu, Qt::Key_Escape);
        QTRY_VERIFY(!menu->isVisible());
        stillThere(u"The main menu"_s);

        player::EqualizerPanel* panel = w.window.playerScreens()->openEqualizer();
        QVERIFY(panel != nullptr);
        QTRY_VERIFY(panel->isVisible());
        QTest::keyClick(panel, Qt::Key_Escape);
        QTRY_VERIFY(!panel->isVisible());
        stillThere(u"The equalizer"_s);

        QLineEdit* search = w.window.topBar()->search();
        w.window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w.window));
        search->setFocus();
        QTRY_VERIFY(search->hasFocus());
        search->setText(u"jazz"_s);
        QTest::keyClick(w.window.windowHandle(), Qt::Key_Escape);
        QVERIFY(search->text().isEmpty());
        stillThere(u"The search field's text"_s);

        // Nothing on top: Esc goes back to where the listener was.
        QTest::keyClick(w.window.windowHandle(), Qt::Key_Escape);
        QTRY_COMPARE(w.window.currentPlace(), int(MainWindow::Home));
    }

    void trayMenuFollowsThePlayer()
    {
        Window w;
        w.desk().setTrayAvailable(true);
        Tray* tray = w.desk().tray();
        QVERIFY(tray != nullptr);
        w.data.apply(u"bar:playing"_s);
        tray->fill();
        QMenu* menu = tray->menu();
        QAction* play = nullptr;
        int presets = 0;
        for (QAction* a : menu->actions()) {
            if (a->objectName() == u"playOrStop") {
                play = a;
            }
            presets += a->objectName() == u"preset" ? 1 : 0;
        }
        QVERIFY(play != nullptr);
        QCOMPARE(play->text(), u"Stop"_s);
        QCOMPARE(presets, std::min<int>(9, static_cast<int>(w.data.library()->favourites().size())));
        play->trigger();
        QVERIFY(!w.data.player()->state().isActive());
        tray->fill();
        for (QAction* a : menu->actions()) {
            if (a->objectName() == u"playOrStop") {
                QCOMPARE(a->text(), u"Play"_s);
            }
        }
    }
};

QTEST_MAIN(TstUiShell)
#include "tst_ui_shell.moc"
