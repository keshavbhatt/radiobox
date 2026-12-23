// The whole window builds headless in both themes at both sizes of the mocks, every state of
// the playing bar can be set, the places and menus open, the design system's guards find no
// fault, and nothing warns on the way.

#include "tk/ui/style.h"
#include "tk/ui/testing.h"
#include "ui/look.h"
#include "ui/model/fake_data.h"
#include "ui/model/sources.h"
#include "ui/pages/home_page.h"
#include "ui/parts/controls.h"
#include "ui/parts/menus.h"
#include "ui/parts/recycle_grid.h"
#include "ui/parts/recycle_list.h"
#include "ui/parts/rows.h"
#include "ui/parts/station_art.h"
#include "ui/parts/shelf.h"
#include "ui/parts/station_card.h"
#include "ui/parts/text_lines.h"
#include "ui/shell/main_window.h"
#include "ui/shell/playing_bar.h"
#include "ui/shell/top_bar.h"

#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QLocale>
#include <QTime>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextDocument>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace radiobox::ui;
using Phase = model::PlayingState::Phase;

namespace {

QStringList g_warnings;
QtMessageHandler g_previous = nullptr;

void catchWarnings(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    // The offscreen platform says what it cannot do (raise, grab the keyboard): not ours.
    if (type != QtDebugMsg && type != QtInfoMsg && !message.startsWith(u"This plugin does not support"_s)) {
        g_warnings << message;
    }
    if (g_previous != nullptr) {
        g_previous(type, context, message);
    }
}

struct Window
{
    model::FakeData data;
    MainWindow window{Sources{*data.catalogue(), *data.library(), *data.player()}};

    Window(const QSize& size)
    {
        window.resize(size);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QCoreApplication::processEvents();
    }
};

} // namespace

class TstUiSmoke : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        g_previous = qInstallMessageHandler(catchWarnings);
        tk::ui::init(*qApp, lookConfig());
        tk::ui::setAnimationsOff(true);
    }

    void cleanupTestCase()
    {
        qInstallMessageHandler(g_previous);
        QVERIFY2(g_warnings.isEmpty(), qPrintable(g_warnings.join(u'\n')));
    }

    void window_data()
    {
        QTest::addColumn<bool>("dark");
        QTest::addColumn<QSize>("size");
        QTest::addColumn<bool>("narrow");
        QTest::newRow("dark 1280") << true << QSize(1280, 800) << false;
        QTest::newRow("light 1280") << false << QSize(1280, 800) << false;
        QTest::newRow("dark 1024") << true << QSize(1024, 640) << false;
        QTest::newRow("light 1024") << false << QSize(1024, 640) << false;
        QTest::newRow("dark 900") << true << QSize(900, 600) << true;
    }

    void window()
    {
        QFETCH(bool, dark);
        QFETCH(QSize, size);
        QFETCH(bool, narrow);
        tk::ui::setTheme(dark ? tk::ui::Theme::Dark : tk::ui::Theme::Light);
        Window w(size);
        QCOMPARE(w.window.isNarrow(), narrow);
        QCOMPARE(w.window.homePage()->shelves().size(), 4);
        QCOMPARE(w.window.homePage()->shelves().first()->cards().size() > 0, true);
        const QStringList faults = tk::ui::testing::allFaults(&w.window);
        QVERIFY2(faults.isEmpty(), qPrintable(faults.join(u'\n')));
    }

    // Every place, Now playing and the search's filters at the smallest window with large text,
    // and in a narrow one: nothing cut, every icon button named, the filters inside the page.
    void everyPlaceLarge_data()
    {
        QTest::addColumn<QSize>("size");
        QTest::addColumn<qreal>("text");
        QTest::newRow("1024 at 13 pt") << QSize(1024, 640) << 13.0;
        QTest::newRow("900 at 10 pt") << QSize(900, 600) << 10.0;
    }

    void everyPlaceLarge()
    {
        QFETCH(QSize, size);
        QFETCH(qreal, text);
        const qreal was = tk::ui::textSize();
        tk::ui::setTextSize(text);
        tk::ui::setTheme(tk::ui::Theme::Light);
        {
            Window w(size);
            w.data.apply(u"bar:playing"_s);
            const auto check = [&w](const QString& where) {
                // The results come after a pause in typing, then the head is laid out again.
                QTest::qWait(400);
                const QStringList faults = tk::ui::testing::allFaults(&w.window);
                QVERIFY2(faults.isEmpty(), qPrintable(where + u": "_s + faults.join(u'\n')));
            };
            for (int place : {MainWindow::Home, MainWindow::Browse, MainWindow::Favourites, MainWindow::History,
                              MainWindow::Recordings}) {
                w.window.openPlace(place);
                check(u"place %1"_s.arg(place));
            }
            model::SearchQuery query;
            query.text = u"jazz"_s;
            w.window.openResults(query);
            check(u"results"_s);
            for (const QComboBox* box : w.window.findChildren<QComboBox*>()) {
                if (box->isVisible() && box->window() == &w.window) {
                    const QRect at(box->mapTo(&w.window, QPoint(0, 0)), box->size());
                    QVERIFY2(at.right() < w.window.width(), qPrintable(box->currentText() + u" goes past the window"_s));
                }
            }
            w.window.toggleNowPlaying();
            check(u"now playing"_s);
        }
        tk::ui::setTextSize(was);
    }

    void everyBarState()
    {
        tk::ui::setTheme(tk::ui::Theme::Dark);
        Window w(QSize(1280, 800));
        PlayingBar* bar = w.window.playingBar();
        for (const QString& name : model::FakeData::barStates()) {
            QVERIFY2(w.data.apply(u"bar:"_s + name), qPrintable(name));
            QCoreApplication::processEvents();
            const QStringList faults = tk::ui::testing::allFaults(&w.window);
            QVERIFY2(faults.isEmpty(), qPrintable(name + u": "_s + faults.join(u'\n')));
        }
        QVERIFY(!w.data.apply(u"bar:no-such-state"_s));

        w.data.apply(u"bar:nothing"_s);
        QVERIFY(!bar->playButton()->isVisible());
        w.data.apply(u"bar:connecting"_s);
        QVERIFY(bar->playButton()->isWaiting());
        QVERIFY(bar->playButton()->isStop());
        QVERIFY(!bar->recordButton()->isEnabled());
        // A grey button says why.
        QVERIFY(bar->recordButton()->toolTip().startsWith(u"Record, once a station plays"_s));
        w.data.apply(u"bar:stopped"_s);
        QVERIFY(!bar->playButton()->isStop());
        QVERIFY(bar->playButton()->toolTip().startsWith(u"Play Bollywood Gold"_s));
        w.data.apply(u"bar:error"_s);
        QVERIFY(bar->tryAgain()->isVisible());
        QVERIFY(!bar->heart()->isVisible());
        w.data.apply(u"bar:reconnecting"_s);
        QVERIFY(bar->playButton()->isWaiting());
        QCOMPARE(bar->subLine()->text(), u"The station dropped out. Reconnecting..."_s);
        w.data.apply(u"bar:recording"_s);
        QVERIFY(bar->recordButton()->toolTip().startsWith(u"Stop recording"_s));
        QVERIFY(bar->sleepButton()->toolTip().startsWith(u"Sleep timer: stops in 24 minutes"_s));
        w.data.apply(u"bar:muted"_s);
        QVERIFY(bar->muteButton()->toolTip().startsWith(u"Sound on"_s));
        QVERIFY(bar->volume()->isQuiet());
    }

    // A bar button that gives way to another keeps the keyboard in the bar: turning the sleep
    // timer off from its menu hid the timer with the keyboard in it, and the ring lit up on the
    // rail.
    void aButtonGivingWayKeepsTheKeyboard()
    {
        Window w(QSize(1280, 800));
        w.window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&w.window));
        PlayingBar* bar = w.window.playingBar();
        w.data.apply(u"bar:sleep"_s);
        QCoreApplication::processEvents();
        QAbstractButton* timer = bar->sleepButton();
        timer->setFocus(Qt::MouseFocusReason);
        w.data.apply(u"bar:playing"_s);
        QCoreApplication::processEvents();
        QVERIFY(bar->sleepButton() != timer);
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(bar->sleepButton()));

        bar->heart()->setFocus(Qt::MouseFocusReason);
        w.data.apply(u"bar:error"_s);
        QCoreApplication::processEvents();
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(bar->tryAgain()));

        w.data.apply(u"bar:playing"_s);
        QCoreApplication::processEvents();
        bar->recordButton()->setFocus(Qt::MouseFocusReason);
        w.data.apply(u"bar:connecting"_s);
        QCoreApplication::processEvents();
        QVERIFY(QApplication::focusWidget() != nullptr);
        QVERIFY2(bar->isAncestorOf(QApplication::focusWidget()), QApplication::focusWidget()->metaObject()->className());
        QVERIFY(!w.window.testAttribute(Qt::WA_KeyboardFocusChange));
    }

    // Owner, 2026-12-20: the bar showed the made-up song picture though Now playing had the cover,
    // and its picture opened Now playing but did not close it.
    void barPictureIsTheCoverAndOpensAndCloses()
    {
        Window w(QSize(1280, 800));
        w.data.apply(u"bar:playing"_s);
        PlayingBar* bar = w.window.playingBar();
        QCoreApplication::processEvents();
        const int was = w.window.currentPlace();
        QTest::mouseClick(bar->art(), Qt::LeftButton);
        QCOMPARE(w.window.currentPlace(), int(MainWindow::NowPlaying));
        QCOMPARE(bar->art()->toolTip(), u"Close Now playing"_s);
        QTest::mouseClick(bar->art(), Qt::LeftButton);
        QCOMPARE(w.window.currentPlace(), was);

        QTemporaryDir dir;
        const QString file = dir.filePath(u"cover.png"_s);
        QImage cover(500, 500, QImage::Format_RGB32);
        cover.fill(QColor(20, 200, 90));
        QVERIFY(cover.save(file));
        StationArt art(48);
        art.resize(48, 48);
        model::Station station;
        station.name = u"Jazz Cellar"_s;
        art.setStation(station);
        art.setSong(true);
        art.setCover(file);
        const QImage drawn = art.grab().toImage();
        QCOMPARE(drawn.pixelColor(drawn.width() / 2, drawn.height() / 2).rgb(), QColor(20, 200, 90).rgb());
        art.setCover({});
        const QImage madeUp = art.grab().toImage();
        QVERIFY(madeUp.pixelColor(madeUp.width() / 2, madeUp.height() / 2).rgb() != QColor(20, 200, 90).rgb());
    }

    void narrowBar()
    {
        Window w(QSize(900, 600));
        w.data.apply(u"bar:recording"_s);
        QVERIFY(!w.window.playingBar()->volume()->isVisible());
        QCOMPARE(w.window.topBar()->search()->placeholderText(), u"Search 64,000 stations"_s);
    }

    void firstStart()
    {
        Window w(QSize(1280, 800));
        QVERIFY(w.data.apply(u"home:first-start"_s));
        QCoreApplication::processEvents();
        QVERIFY(w.window.homePage()->isFirstStart());
        QCOMPARE(w.window.homePage()->shelves().size(), 3);
        QCOMPARE(w.window.playingBar()->state().phase, Phase::Nothing);
    }

    void places()
    {
        Window w(QSize(1280, 800));
        QCOMPARE(w.window.currentPlace(), int(MainWindow::Home));
        w.window.openPlace(MainWindow::History);
        w.window.openPlace(MainWindow::Recordings);
        QVERIFY(w.window.goBack());
        QCOMPARE(w.window.currentPlace(), int(MainWindow::History));
        w.window.toggleNowPlaying();
        QCOMPARE(w.window.currentPlace(), int(MainWindow::NowPlaying));
        QVERIFY(w.window.playingBar()->nowPlayingButton()->toolTip().startsWith(u"Close Now playing"_s));
        w.window.toggleNowPlaying();
        QCOMPARE(w.window.currentPlace(), int(MainWindow::History));

        QTest::keyClick(&w.window, Qt::Key_K, Qt::ControlModifier);
        QVERIFY(w.window.topBar()->search()->hasFocus());
    }

    void spacePlaysAndStops()
    {
        Window w(QSize(1280, 800));
        w.window.setFocus();
        QVERIFY(w.window.playingBar()->state().isActive());
        QTest::keyClick(&w.window, Qt::Key_Space);
        QVERIFY(!w.window.playingBar()->state().isActive());
        QTest::keyClick(&w.window, Qt::Key_Space);
        QVERIFY(w.window.playingBar()->state().isActive());
    }

    void menus()
    {
        Window w(QSize(1280, 800));
        QMenu* menu = w.window.openMainMenu();
        QVERIFY(menu->isVisible());
        QCOMPARE(menuAction(menu, u"quit"_s)->text(), u"Quit"_s);
        const QPoint button = w.window.topBar()->menuButton()->mapToGlobal(QPoint(0, 0));
        QVERIFY(menu->geometry().top() > button.y());
        menu->close();

        const model::Station gold = model::FakeData::station(u"gold"_s);
        QMenu* station = w.window.openStationMenu(gold, nullptr, QPoint(10, 10));
        QCOMPARE(menuAction(station, u"favourite"_s)->text(), u"Remove from Favourites"_s);
        station->close();
        QMenu* other = stationMenu(model::FakeData::station(u"rock"_s), false, &w.window);
        QCOMPARE(menuAction(other, u"favourite"_s)->text(), u"Add to Favourites"_s);
        delete other;
    }

    // A name is marked where the search matched it, case and accents aside, as the search
    // finds it ("cafe del mar" in "Café del Mar Radio" was found but not marked).
    // A card or row taken away while it has the keyboard hands it to the one before it, not to
    // the next control in the window: unfavouriting the last card left a focus ring on the
    // rail's Settings.
    void aRemovedCardHandsTheKeyboardBack()
    {
        QWidget holder;
        auto* layout = new QVBoxLayout(&holder);
        const auto make = [](QWidget* parent) {
            auto* b = new QPushButton(u"card"_s, parent);
            b->setFocusPolicy(Qt::StrongFocus);
            b->setMinimumHeight(30);
            return b;
        };
        const auto fill = [](QWidget*, int) {};
        auto* grid = new RecycleGrid(make, fill, 4, &holder);
        auto* list = new RecycleList([make](int, QWidget* parent) { return make(parent); }, fill, &holder);
        auto* after = new QPushButton(u"after"_s, &holder);
        layout->addWidget(grid);
        layout->addWidget(list);
        layout->addWidget(after);
        grid->setColumns(3);
        grid->setCount(3);
        list->setCount(3);
        holder.resize(600, 400);
        holder.show();
        holder.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&holder));
        QVERIFY(grid->card(2) != nullptr && list->row(2) != nullptr);

        QTest::mouseClick(grid->card(2), Qt::LeftButton);
        grid->setCount(2);
        QCOMPARE(QApplication::focusWidget(), grid->card(1));
        QVERIFY(!holder.testAttribute(Qt::WA_KeyboardFocusChange));

        QTest::mouseClick(list->row(2), Qt::LeftButton);
        list->setCount(2);
        QCOMPARE(QApplication::focusWidget(), list->row(1));

        // A card that had the keyboard before it went elsewhere takes nothing back.
        QTest::mouseClick(grid->card(1), Qt::LeftButton);
        QTest::mouseClick(after, Qt::LeftButton);
        QCOMPARE(QApplication::focusWidget(), after);
        grid->setCount(1);
        QCOMPARE(QApplication::focusWidget(), after);

        // The last one gone: the keyboard stays in the place, not on the next control.
        QTest::mouseClick(grid->card(0), Qt::LeftButton);
        grid->setCount(0);
        QVERIFY(QApplication::focusWidget() != after);
        // A place hides its grid when it is left empty.
        QTest::mouseClick(list->row(1), Qt::LeftButton);
        list->hide();
        QVERIFY(QApplication::focusWidget() != after);
        QVERIFY(!holder.testAttribute(Qt::WA_KeyboardFocusChange));
    }

    void matchesAreMarkedAsTheyAreFound()
    {
        QCOMPARE(matchIn(u"Café del Mar Radio"_s, u"cafe del mar"_s), (std::pair<qsizetype, qsizetype>{0, 12}));
        QCOMPARE(matchIn(u"MC2 Cafè Del Mar"_s, u"CAFE"_s), (std::pair<qsizetype, qsizetype>{4, 8}));
        QCOMPARE(matchIn(u"Radio Rock"_s, u"rock"_s), (std::pair<qsizetype, qsizetype>{6, 10}));
        QCOMPARE(matchIn(u"Jazz"_s, u"rock"_s), (std::pair<qsizetype, qsizetype>{-1, -1}));
        QCOMPARE(matchIn(u"Jazz"_s, QString()), (std::pair<qsizetype, qsizetype>{-1, -1}));
        // A name written with combining accents keeps them inside the mark.
        QCOMPARE(matchIn(u"Cafe\u0301 Noir"_s, u"cafe"_s), (std::pair<qsizetype, qsizetype>{0, 5}));
    }

    void parts()
    {
        model::Station dead = model::FakeData::station(u"rock"_s);
        dead.answering = false;
        dead.isNew = true;
        StationRow row(dead);
        row.setMatch(u"rock"_s);
        row.resize(900, row.sizeHint().height());
        row.show();
        QVERIFY(row.tryAnyway()->isVisibleTo(&row));
        QVERIFY(!row.heart()->toolTip().isEmpty());
        StationRow live(model::FakeData::station(u"jazz"_s));
        live.setFavourite(true);
        QVERIFY(live.heart()->toolTip().startsWith(u"Remove from Favourites"_s));
        QVERIFY(!live.tryAnyway()->isVisibleTo(&live));

        SongRow song({u"Camille Darcy Trio"_s, u"Blue Hour in Lyon"_s, {}, {}},
                     {.picture = true, .station = u"Jazz Cellar"_s, .hue = 30, .time = u"21:42"_s});
        song.resize(900, song.sizeHint().height());
        song.show();
        const QStringList faults = tk::ui::testing::allFaults(&song) + tk::ui::testing::allFaults(&row);
        QVERIFY2(faults.isEmpty(), qPrintable(faults.join(u'\n')));
    }

    // Times of day differ in width ("9:42 pm", "11:26 pm"), yet the station column stays in line
    // from row to row.
    void songTimesKeepTheColumnsInLine()
    {
        auto stationX = [](const QString& time) {
            SongRow song({u"Camille Darcy Trio"_s, u"Blue Hour in Lyon"_s, {}, {}},
                         {.picture = true, .station = u"Jazz Cellar"_s, .hue = 30, .time = time});
            song.resize(900, song.sizeHint().height());
            song.show();
            for (QLabel* label : song.findChildren<QLabel*>()) {
                if (label->text() == u"Jazz Cellar"_s) {
                    return label->x();
                }
            }
            return -1;
        };
        const int first = stationX(timeOfDay(QTime(9, 42)));
        QVERIFY(first > 0);
        QCOMPARE(stationX(timeOfDay(QTime(23, 26))), first);
    }

    // A station's name, place and style come from the directory, where anyone writes them: tags
    // in them show as written, in the words and in the tooltips, and make no link or picture.
    // Delete deletes the recording that has the keyboard, among many.
    void deleteDeletesTheRecordingInFocus()
    {
        QWidget holder;
        auto* rows = new QVBoxLayout(&holder);
        auto* first = new RecordingRow(u"one.mp3"_s, u"Jazz Cellar"_s, 30, u"1 MB"_s, &holder);
        auto* second = new RecordingRow(u"two.mp3"_s, u"Jazz Cellar"_s, 30, u"1 MB"_s, &holder);
        rows->addWidget(first);
        rows->addWidget(second);
        holder.show();
        holder.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&holder));
        QSignalSpy firstGone(first, &RecordingRow::removeRequested);
        QSignalSpy secondGone(second, &RecordingRow::removeRequested);
        second->setFocus(Qt::TabFocusReason);
        QTest::keyClick(second, Qt::Key_Delete);
        QCOMPARE(secondGone.size(), 1);
        QCOMPARE(firstGone.size(), 0);
    }

    // The recording's time is drawn; a screen reader hears it through the mark's name. Play
    // turning into Stop is told the same way.
    void theRecordingTimeAndPlayingAreHeard()
    {
        static QList<std::pair<const QObject*, QAccessible::Event>> told;
        told.clear();
        QAccessible::installUpdateHandler([](QAccessibleEvent* event) { told.append({event->object(), event->type()}); });
        const auto heard = [](const QObject* object) {
            return std::any_of(told.begin(), told.end(), [object](const auto& each) {
                return each.first == object && each.second == QAccessible::NameChanged;
            });
        };
        RecordingMark mark;
        mark.setText(u"Recording 00:07"_s);
        QCOMPARE(mark.accessibleName(), u"Recording 00:07"_s);
        QVERIFY(heard(&mark));
        PlayButton play(48);
        play.setStop(false);
        told.clear();
        play.setStop(true);
        QCOMPARE(play.accessibleName(), u"Stop"_s);
        QVERIFY(heard(&play));
        QAccessible::installUpdateHandler(nullptr);
    }

    void outsideWordsShowAsWritten()
    {
        const QString tags = u"<b>x</b><a href='http://e'>y</a><img src='z.png'>"_s;
        model::Station station = model::FakeData::station(u"jazz"_s);
        station.name = tags + u" FM with a name long enough to be cut in a narrow row"_s;
        station.country = tags;
        station.styles = tags;
        QWidget holder;
        auto* column = new QVBoxLayout(&holder);
        auto* row = new StationRow(station, &holder);
        auto* card = new StationCard(station, &holder);
        auto* file = new RecordingRow(station.name, tags, 30, u"1 MB"_s, &holder);
        column->addWidget(row);
        column->addWidget(card);
        column->addWidget(file);
        holder.resize(260, 600);
        holder.show();
        QVERIFY(QTest::qWaitForWindowExposed(&holder));
        holder.repaint();
        QStringList faults;
        const auto all = holder.findChildren<QWidget*>();
        for (QWidget* w : all) {
            if (auto* words = qobject_cast<QLabel*>(w);
                words != nullptr && Qt::mightBeRichText(words->text()) && words->textFormat() != Qt::PlainText) {
                faults << u"words read as rich text: "_s + words->text();
            }
            const QString tip = w->toolTip();
            if (tip.contains(u"<b>"_s) || tip.contains(u"&lt;b&gt;"_s)) {
                QTextDocument shown;
                if (Qt::mightBeRichText(tip)) {
                    shown.setHtml(tip);
                } else {
                    shown.setPlainText(tip);
                }
                if (!shown.toPlainText().contains(u"<b>x</b>"_s)) {
                    faults << u"a tooltip reads the name as rich text: "_s + tip;
                }
            }
        }
        QVERIFY(!card->toolTip().isEmpty());
        QVERIFY2(faults.isEmpty(), qPrintable(faults.join(u'\n')));
    }
};

QTEST_MAIN(TstUiSmoke)
#include "tst_ui_smoke.moc"
