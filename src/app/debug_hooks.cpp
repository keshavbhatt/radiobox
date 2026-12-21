#include "app/debug_hooks.h"

#include "app/perf_debug.h"
#include "app/player_debug.h"
#include "app/shell_debug.h"
#include "tk/ui/overlays.h"
#include "tk/ui/style.h"
#include "tk/ui/testing.h"
#include "ui/model/fake_data.h"
#include "ui/pages/favourites_page.h"
#include "ui/pages/history_page.h"
#include "ui/pages/recordings_page.h"
#include "ui/pages/home_page.h"
#include "ui/pages/results_page.h"
#include "ui/sheets/station_sheet.h"
#include "ui/sheets/transfer_sheets.h"
#include "ui/parts/choice_box.h"
#include "ui/parts/rows.h"
#include "ui/parts/shelf.h"
#include "ui/parts/station_card.h"
#include "ui/shell/main_window.h"
#include "ui/shell/top_bar.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractProxyModel>
#include <QListView>
#include <QMouseEvent>
#include <QApplication>
#include <QElapsedTimer>
#include <QFont>
#include <QDir>
#include <QRadioButton>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QScreen>
#include <QPixmap>
#include <QPushButton>
#include <QScrollBar>
#include <QToolButton>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace radiobox::app {

namespace {

constexpr int kSettleMs = 1500;
constexpr int kStepMs = 350;
constexpr qint64 kFrameMs = 16; // one frame at 60 Hz

using ui::MainWindow;

/// The first card of the first shelf showing `key`'s station, or the first card at all.
ui::StationCard* cardOf(const MainWindow& window, const QString& key)
{
    const QString id = ui::model::FakeData::station(key).id;
    ui::StationCard* first = nullptr;
    for (ui::Shelf* shelf : window.homePage()->shelves()) {
        for (ui::StationCard* card : shelf->cards()) {
            if (first == nullptr) {
                first = card;
            }
            if (card->station().id == id) {
                return card;
            }
        }
    }
    return first;
}

/// A press and a release of the left button at `at`, as the pointer gives them.
void pointerClick(QWidget* widget, const QPoint& at)
{
    const QPointF global = widget->mapToGlobal(QPointF(at));
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(at), global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(widget, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(at), global, Qt::LeftButton, Qt::NoButton,
                        Qt::NoModifier);
    QApplication::sendEvent(widget, &release);
}

/// `pick:<kind>=<key>`: opens a filter's list and chooses `key` in it with the pointer, timed;
/// `pick:<kind>` only opens it.
/// Clicks the choice named by `key` (its code, any case of it, or its shown name) in the open
/// list. The real station list fills the list a moment after it opens: look again for some seconds.
void pickWhenListed(ui::ChoiceBox* box, const QString& key, const QString& kind, int left)
{
    QAbstractItemView* view = box->openList();
    int at = box->findData(key);
    if (at < 0) {
        at = box->findData(key, Qt::UserRole, Qt::MatchFixedString);
    }
    if (at < 0) {
        at = box->findText(key, Qt::MatchFixedString);
    }
    if (at < 0) {
        at = box->findText(key, Qt::MatchStartsWith);
    }
    if ((at < 0 || view == nullptr) && left > 0) {
        QTimer::singleShot(500, box, [box, key, kind, left] { pickWhenListed(box, key, kind, left - 1); });
        return;
    }
    if (at < 0 || view == nullptr) {
        qWarning("RADIOBOX_DEBUG_OPEN: no %s \"%s\" among %d", qPrintable(kind), qPrintable(key), box->count());
        return;
    }
    const auto* narrowed = qobject_cast<const QAbstractProxyModel*>(view->model());
    const QModelIndex index = narrowed->mapFromSource(box->model()->index(at, 0));
    view->scrollTo(index);
    QElapsedTimer chosen;
    chosen.start();
    pointerClick(view->viewport(), view->visualRect(index).center());
    qInfo("RADIOBOX_DEBUG_OPEN: %s chosen in %lld ms", qPrintable(kind), chosen.elapsed());
}

void pickFilter(MainWindow& window, const QString& rest)
{
    const QString kind = rest.section(u'=', 0, 0);
    const QString key = rest.section(u'=', 1);
    static const QStringList kinds{u"country"_s, u"language"_s, u"style"_s, u"format"_s};
    if (!kinds.contains(kind)) {
        qWarning("RADIOBOX_DEBUG_OPEN: no filter \"%s\"", qPrintable(kind));
        return;
    }
    ui::ChoiceBox* box = window.resultsPage()->filter(static_cast<ui::model::ChoiceKind>(kinds.indexOf(kind)));
    QElapsedTimer clock;
    clock.start();
    pointerClick(box, box->rect().center());
    qInfo("RADIOBOX_DEBUG_OPEN: %s list opened in %lld ms", qPrintable(kind), clock.elapsed());
    if (key.isEmpty()) {
        return;
    }
    QTimer::singleShot(800, box, [box, key, kind] { pickWhenListed(box, key, kind, 12); });
}

/// `filter:<kind>=<key>`: country, language, style, quality or format set as if chosen.
void openFilter(MainWindow& window, const QString& rest)
{
    const QString kind = rest.section(u'=', 0, 0);
    const QString key = rest.section(u'=', 1);
    ui::ResultsPage* results = window.resultsPage();
    static const QStringList kinds{u"country"_s, u"language"_s, u"style"_s, u"format"_s};
    ui::ChoiceBox* box = kind == u"quality"_s ? results->quality()
                         : kinds.contains(kind)
                             ? results->filter(static_cast<ui::model::ChoiceKind>(kinds.indexOf(kind)))
                             : nullptr;
    if (box == nullptr) {
        qWarning("RADIOBOX_DEBUG_OPEN: no filter \"%s\"", qPrintable(kind));
        return;
    }
    box->setCurrentKey(key);
    Q_EMIT box->chosen();
    // Chosen with the pointer: no keyboard focus ring left behind.
    if (QWidget* focus = QApplication::focusWidget()) {
        focus->clearFocus();
    }
}

/// `row:hover=<i>` or `row:menu=<i>`: a row of the results under the pointer, or its menu open;
/// `row:play=<i>` clicks it, `row:fav=<i>` makes its station a favourite.
void openRow(MainWindow& window, const QString& rest)
{
    const int index = rest.section(u'=', 1).toInt();
    ui::StationRow* row = window.resultsPage()->row(index);
    if (row == nullptr) {
        qWarning("RADIOBOX_DEBUG_OPEN: no row %d", index);
        return;
    }
    if (rest.startsWith(u"play"_s)) {
        // As the pointer does it, timed: the click and all the window does about it.
        QElapsedTimer clock;
        clock.start();
        pointerClick(row, row->rect().center());
        qInfo("RADIOBOX_DEBUG_OPEN: row %d clicked in %lld ms", index, clock.elapsed());
        return;
    }
    if (rest.startsWith(u"fav"_s)) {
        window.changeFavourite(row->station(), true);
        return;
    }
    row->setForcedHover(true);
    if (rest.startsWith(u"menu"_s)) {
        window.openStationMenu(row->station(), row->moreButton(), {});
    }
}

/// `results:<kind>=<key>`: the results of one filter, as a Browse chip opens them (style,
/// country, language).
void openResultsOf(MainWindow& window, const QString& rest)
{
    ui::model::SearchQuery query;
    const QString kind = rest.section(u'=', 0, 0);
    const QString key = rest.section(u'=', 1);
    if (kind == u"style"_s) {
        query.style = key;
    } else if (kind == u"country"_s) {
        query.country = key;
    } else if (kind == u"language"_s) {
        query.language = key;
    } else {
        qWarning("RADIOBOX_DEBUG_OPEN: no results of \"%s\"", qPrintable(rest));
        return;
    }
    window.openResults(query);
}

/// `fav:<what>`: list, cards, folder=<name>, hover=<key or index>, menu=<index>, more, remove=<key>,
/// imported, empty.
void openFavourites(MainWindow& window, ui::model::FakeData* data, const QString& rest)
{
    ui::FavouritesPage* page = window.favouritesPage();
    window.openPlace(MainWindow::Favourites);
    const QString what = rest.section(u'=', 0, 0);
    const QString arg = rest.section(u'=', 1);
    if (what == u"list"_s) {
        page->setView(ui::FavouritesPage::View::List);
    } else if (what == u"cards"_s) {
        page->setView(ui::FavouritesPage::View::Cards);
    } else if (what == u"folder"_s) {
        for (const ui::model::Folder& f : window.library().folders()) {
            if (f.name == arg) {
                page->openFolder(f.id);
            }
        }
    } else if (what == u"hover"_s || what == u"menu"_s) {
        if (page->view() == ui::FavouritesPage::View::Cards) {
            if (ui::StationCard* card = page->card(arg)) {
                card->setForcedHover(true);
                if (what == u"menu"_s) {
                    window.openFavouriteMenu(card->station(), card->moreButton(), {});
                }
            }
        } else if (ui::StationRow* row = page->row(arg.toInt())) {
            row->setForcedHover(true);
            if (what == u"menu"_s) {
                window.openFavouriteMenu(row->station(), row->moreButton(), {});
            }
        }
    } else if (what == u"more"_s) {
        page->openMoreMenu();
    } else if (what == u"remove"_s) {
        window.changeFavourite(ui::model::FakeData::station(arg), false);
    } else if (data == nullptr || !data->apply(u"fav:"_s + rest)) {
        qWarning("RADIOBOX_DEBUG_OPEN: nothing called \"fav:%s\"", qPrintable(rest));
    }
}

constexpr int kHoverTries = 100;

void hoverHistoryRow(ui::HistoryPage* page, int at, int triesLeft)
{
    ui::RowFrame* row = page->view() == ui::HistoryPage::View::Songs
                            ? static_cast<ui::RowFrame*>(page->songRows().value(at))
                            : static_cast<ui::RowFrame*>(page->stationRows().value(at));
    if (row != nullptr) {
        row->setForcedHover(true);
    } else if (triesLeft > 0) {
        QTimer::singleShot(10, page, [page, at, triesLeft] { hoverHistoryRow(page, at, triesLeft - 1); });
    }
}

/// `hist:<what>`: songs, stations, hover=<index>, empty.
void openHistory(MainWindow& window, ui::model::FakeData* data, const QString& rest)
{
    ui::HistoryPage* page = window.historyPage();
    window.openPlace(MainWindow::History);
    const QString what = rest.section(u'=', 0, 0);
    const QString arg = rest.section(u'=', 1);
    if (what == u"songs"_s) {
        page->setView(ui::HistoryPage::View::Songs);
    } else if (what == u"stations"_s) {
        page->setView(ui::HistoryPage::View::Stations);
    } else if (what == u"search"_s) {
        page->searchBox()->show();
        page->searchBox()->setText(arg);
    } else if (what == u"hover"_s) {
        // The history is read off the window's thread: the rows come a moment later.
        hoverHistoryRow(page, arg.toInt(), kHoverTries);
    } else if (data == nullptr || !data->apply(u"hist:"_s + rest)) {
        qWarning("RADIOBOX_DEBUG_OPEN: nothing called \"hist:%s\"", qPrintable(rest));
    }
}

/// `rec:<what>`: hover=<index>, whole, empty.
void openRecordings(MainWindow& window, ui::model::FakeData* data, const QString& rest)
{
    ui::RecordingsPage* page = window.recordingsPage();
    window.openPlace(MainWindow::Recordings);
    const QString what = rest.section(u'=', 0, 0);
    const QString arg = rest.section(u'=', 1);
    if (what == u"hover"_s) {
        QList<ui::RowFrame*> files;
        for (ui::RowFrame* row : page->rows()) {
            if (row != page->liveRow()) {
                files << row;
            }
        }
        if (ui::RowFrame* row = files.value(arg.toInt())) {
            row->setForcedHover(true);
        }
    } else if (what == u"whole"_s) {
        page->setSongs(false);
    } else if (data == nullptr || !data->apply(u"rec:"_s + rest)) {
        qWarning("RADIOBOX_DEBUG_OPEN: nothing called \"rec:%s\"", qPrintable(rest));
    }
}

/// `sheet:add`, `sheet:add=<address>`, `sheet:checking=<address>`, `sheet:edit=<key>`.
void openSheet(MainWindow& window, ui::model::FakeData* data, const QString& rest)
{
    const QString what = rest.section(u'=', 0, 0);
    const QString arg = rest.section(u'=', 1);
    if (what == u"edit"_s) {
        window.openEditStation(ui::model::FakeData::station(arg));
        return;
    }
    if (what == u"import"_s) {
        if (arg.isEmpty()) {
            window.openImport();
        } else {
            window.openImportRead(arg, {});
        }
        return;
    }
    if (what == u"export"_s) {
        ui::ExportSheet* sheet = window.openExport();
        if (arg == u"backup"_s) {
            sheet->backupChoice()->setChecked(true);
        } else if (arg == u"saved"_s) {
            sheet->saveTo(QDir(QDir::tempPath()).filePath(sheet->suggestedName()));
        }
        return;
    }
    if (what == u"accept"_s) {
        for (tk::ui::Sheet* sheet : window.findChildren<tk::ui::Sheet*>()) {
            if (sheet->isOpen() && sheet->primaryButton() != nullptr) {
                sheet->primaryButton()->click();
            }
        }
        return;
    }
    if (what != u"add"_s && what != u"checking"_s) {
        qWarning("RADIOBOX_DEBUG_OPEN: no sheet \"%s\"", qPrintable(rest));
        return;
    }
    if (data != nullptr) {
        data->library()->setChecksHeld(what == u"checking"_s);
    }
    ui::StationSheet* sheet = window.openAddStation();
    if (!arg.isEmpty()) {
        sheet->address()->setText(arg);
        sheet->checkNow();
    }
}

void open(MainWindow& window, ui::model::FakeData* data, const QString& step)
{
    const QString what = step.section(u':', 0, 0);
    const QString rest = step.section(u':', 1);
    static const QStringList places{u"home"_s,       u"browse"_s, u"favourites"_s, u"history"_s,
                                    u"recordings"_s, u"now-playing"_s};
    if (what == u"home"_s && !rest.isEmpty()) {
        if (rest == u"hover"_s) {
            if (ui::StationCard* card = cardOf(window, u"gold"_s)) {
                card->setForcedHover(true);
            }
        } else if (data == nullptr || !data->apply(step)) {
            qWarning("RADIOBOX_DEBUG_OPEN: nothing called \"%s\"", qPrintable(step));
        }
        window.openPlace(MainWindow::Home);
    } else if (places.contains(what)) {
        window.openPlace(static_cast<int>(places.indexOf(what)));
    } else if (what == u"bar"_s) {
        if (data == nullptr || !data->apply(step)) {
            qWarning("RADIOBOX_DEBUG_OPEN: no bar state \"%s\"", qPrintable(rest));
        }
    } else if (what == u"setup"_s) {
        if (data == nullptr || !data->apply(step)) {
            qWarning("RADIOBOX_DEBUG_OPEN: no setup state \"%s\"", qPrintable(rest));
        }
    } else if (what == u"online"_s) {
        if (data == nullptr || !data->apply(step)) {
            qWarning("RADIOBOX_DEBUG_OPEN: no online state \"%s\"", qPrintable(rest));
        }
    } else if (what == u"player"_s) {
        if (!openPlayerStep(window, rest)) {
            qWarning("RADIOBOX_DEBUG_OPEN: no player step \"%s\"", qPrintable(rest));
        }
    } else if (what == u"perf"_s) {
        if (!openPerfStep(window, rest)) {
            qWarning("RADIOBOX_DEBUG_OPEN: no perf step \"%s\"", qPrintable(rest));
        }
    } else if (what == u"shell"_s) {
        if (!openShellStep(window, data, rest)) {
            qWarning("RADIOBOX_DEBUG_OPEN: no shell step \"%s\"", qPrintable(rest));
        }
    } else if (what == u"settings"_s) {
        // settings or settings:4 (a page, counted from 0: 4 is Appearance).
        window.openSettings(rest.isEmpty() ? 0 : rest.toInt());
    } else if (what == u"accent"_s) {
        // accent:blue clicks that swatch in an open Settings.
        if (auto* swatch = window.findChild<QAbstractButton*>(u"accent-"_s + rest)) {
            swatch->click();
        } else {
            qWarning("RADIOBOX_DEBUG_OPEN: no accent \"%s\" (open settings:4 first)", qPrintable(rest));
        }
    } else if (what == u"switch"_s) {
        // switch:backdrop clicks that switch in an open Settings (settings:4 first).
        if (auto* toggle = window.findChild<QAbstractButton*>(rest); toggle != nullptr && toggle->isVisible()) {
            toggle->click();
        } else {
            qWarning("RADIOBOX_DEBUG_OPEN: no switch \"%s\" shown", qPrintable(rest));
        }
    } else if ((what == u"logo"_s || what == u"cover"_s) && data != nullptr) {
        // logo:<file> and cover:<file>: the playing station's logo or the song's cover, a file on
        // this computer, for the pictures' grabs (cover: alone takes the cover away).
        ui::model::PlayingState state = data->player()->state();
        if (what == u"logo"_s) {
            state.station.logoFile = rest;
            state.station.logoAddress.clear();
        } else {
            state.song.coverFile = rest;
        }
        data->player()->setState(state);
    } else if (what == u"back"_s) {
        window.goBack();
    } else if (what == u"menu"_s && rest == u"main"_s) {
        window.openMainMenu();
    } else if (what == u"menu"_s && rest == u"station"_s) {
        if (ui::StationCard* card = cardOf(window, u"gold"_s)) {
            card->setForcedHover(true);
            window.openStationMenu(card->station(), card->moreButton(), {});
        }
    } else if (what == u"search"_s) {
        window.topBar()->search()->setText(rest);
    } else if (what == u"focus"_s && rest == u"search"_s) {
        window.topBar()->search()->setFocus(Qt::ShortcutFocusReason);
        window.topBar()->search()->end(false);
    } else if (what == u"filter"_s) {
        openFilter(window, rest);
    } else if (what == u"pick"_s) {
        pickFilter(window, rest);
    } else if (what == u"find"_s) {
        // `find:<words>`: typed into the field over the open filter's list.
        for (const ui::ChoiceBox* box : window.resultsPage()->findChildren<ui::ChoiceBox*>()) {
            if (box->findField() != nullptr) {
                box->findField()->setText(rest);
            }
        }
    } else if (what == u"scroll"_s) {
        // `scroll:<steps>`: the results scrolled down by wheel-sized steps, each timed.
        QScrollBar* bar = window.resultsPage()->verticalScrollBar();
        qint64 worst = 0;
        int worstAt = 0;
        int over = 0;
        QElapsedTimer all;
        all.start();
        const int steps = rest.toInt();
        for (int i = 0; i < steps && bar->value() < bar->maximum(); ++i) {
            QElapsedTimer one;
            one.start();
            bar->setValue(bar->value() + (bar->singleStep() * 3));
            QCoreApplication::sendPostedEvents();
            const qint64 took = one.elapsed();
            over += took > kFrameMs ? 1 : 0;
            if (took > worst) {
                worst = took;
                worstAt = i;
            }
        }
        const QList<ui::StationRow*> rows = window.resultsPage()->findChildren<ui::StationRow*>();
        qInfo("RADIOBOX_DEBUG_OPEN: scrolled to %d of %d in %lld ms, worst step %lld ms (step %d), %d steps over "
              "a frame, %lld rows",
              bar->value(), bar->maximum(), all.elapsed(), worst, worstAt, over, static_cast<long long>(rows.size()));
    } else if (what == u"sort"_s && rest == u"open"_s) {
        window.resultsPage()->sort()->showPopup();
    } else if (what == u"row"_s) {
        openRow(window, rest);
    } else if (what == u"results"_s) {
        openResultsOf(window, rest);
    } else if (what == u"rows"_s) {
        // How many rows the results page holds, and how many of them are in sight.
        const QList<ui::StationRow*> rows = window.resultsPage()->findChildren<ui::StationRow*>();
        const auto shown = std::count_if(rows.cbegin(), rows.cend(), [](const ui::StationRow* r) { return r->isVisible(); });
        qInfo("RADIOBOX_DEBUG_OPEN: %lld rows, %lld shown", static_cast<long long>(rows.size()), static_cast<long long>(shown));
    } else if (what == u"sheet"_s) {
        openSheet(window, data, rest);
    } else if (what == u"fav"_s) {
        openFavourites(window, data, rest);
    } else if (what == u"hist"_s) {
        openHistory(window, data, rest);
    } else if (what == u"rec"_s) {
        openRecordings(window, data, rest);
    } else if (what == u"wait"_s) {
        return;
    } else {
        qWarning("RADIOBOX_DEBUG_OPEN: nothing called \"%s\"", qPrintable(step));
    }
}

void grab(MainWindow& window, const QString& file)
{
    const QStringList faults = tk::ui::testing::allFaults(&window);
    for (const QString& fault : faults) {
        qWarning("fault: %s", qPrintable(fault));
    }
    // RADIOBOX_DEBUG_GRAB_SCREEN takes what the window last put on the screen, painting faults
    // and all, where grab() paints the window afresh.
    QWidget* target = playerGrabTarget(window);
    QPixmap picture = qEnvironmentVariableIsSet("RADIOBOX_DEBUG_GRAB_SCREEN")
                          ? window.screen()->grabWindow(target->winId())
                          : target->grab();
    QPainter p(&picture);
    // A menu is a window of its own (with its shadow, the window holding it): drawn over the
    // window where it stands.
    for (QWidget* top : QApplication::topLevelWidgets()) {
        if (top != &window && top->isVisible() && top->windowType() == Qt::Popup) {
            p.drawPixmap(target->mapFromGlobal(top->mapToGlobal(QPoint())), top->grab());
        }
    }
    p.end();
    const bool saved = picture.save(file);
    QCoreApplication::exit(saved ? 0 : 3);
}

void run(MainWindow* window, ui::model::FakeData* data, QStringList steps)
{
    if (steps.isEmpty()) {
        const QString file = qEnvironmentVariable("RADIOBOX_DEBUG_GRAB");
        if (!file.isEmpty()) {
            bool given = false;
            const int ms = qEnvironmentVariableIntValue("RADIOBOX_DEBUG_GRAB_MS", &given);
            QTimer::singleShot(given ? ms : kSettleMs, window, [window, file] { grab(*window, file); });
        }
        return;
    }
    const QString step = steps.takeFirst();
    open(*window, data, step);
    const int wait = step.startsWith(u"wait:"_s) ? step.section(u':', 1).toInt() : kStepMs;
    QTimer::singleShot(wait, window, [window, data, steps] { run(window, data, steps); });
}

} // namespace

void applyDebugLook()
{
    const QString theme = qEnvironmentVariable("RADIOBOX_DEBUG_THEME");
    if (!theme.isEmpty()) {
        tk::ui::setTheme(theme == u"light"_s ? tk::ui::Theme::Light : tk::ui::Theme::Dark);
    }
    if (const double pt = qEnvironmentVariable("RADIOBOX_DEBUG_DESKTOP_PT").toDouble(); pt > 0) {
        QFont font = QApplication::font();
        font.setPointSizeF(pt);
        QApplication::setFont(font);
    }
    if (const double size = qEnvironmentVariable("RADIOBOX_DEBUG_TEXT_SIZE").toDouble(); size > 0) {
        tk::ui::setTextSize(size);
    }
    if (qEnvironmentVariableIsSet("RADIOBOX_DEBUG_GRAB")) {
        tk::ui::setAnimationsOff(true);
    }
}

void installDebugHooks(MainWindow& window, ui::model::FakeData* data)
{
    const QStringList size = qEnvironmentVariable("RADIOBOX_DEBUG_WINDOW_SIZE").split(u'x');
    if (size.size() == 2) {
        window.resize(size.first().toInt(), size.last().toInt());
    }
    installTimerCensus();
    const QStringList steps = qEnvironmentVariable("RADIOBOX_DEBUG_OPEN").split(u';', Qt::SkipEmptyParts);
    if (!steps.isEmpty() || qEnvironmentVariableIsSet("RADIOBOX_DEBUG_GRAB")) {
        QTimer::singleShot(kStepMs, &window, [w = &window, data, steps] { run(w, data, steps); });
    }
}

} // namespace radiobox::app
