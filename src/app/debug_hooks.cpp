#include "app/debug_hooks.h"

#include "tk/ui/style.h"
#include "tk/ui/testing.h"
#include "ui/model/fake_data.h"
#include "ui/pages/home_page.h"
#include "ui/pages/results_page.h"
#include "ui/parts/choice_box.h"
#include "ui/parts/rows.h"
#include "ui/parts/shelf.h"
#include "ui/parts/station_card.h"
#include "ui/shell/main_window.h"
#include "ui/shell/top_bar.h"

#include <QAbstractButton>
#include <QApplication>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QToolButton>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace radiobird::app {

namespace {

constexpr int kSettleMs = 1500;
constexpr int kStepMs = 350;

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
        qWarning("RADIOBIRD_DEBUG_OPEN: no filter \"%s\"", qPrintable(kind));
        return;
    }
    box->setCurrentKey(key);
    Q_EMIT box->chosen();
    // Chosen with the pointer: no keyboard focus ring left behind.
    if (QWidget* focus = QApplication::focusWidget()) {
        focus->clearFocus();
    }
}

/// `row:hover=<i>` or `row:menu=<i>`: a row of the results under the pointer, or its menu open.
void openRow(MainWindow& window, const QString& rest)
{
    const int index = rest.section(u'=', 1).toInt();
    ui::StationRow* row = window.resultsPage()->row(index);
    if (row == nullptr) {
        qWarning("RADIOBIRD_DEBUG_OPEN: no row %d", index);
        return;
    }
    row->setForcedHover(true);
    if (rest.startsWith(u"menu"_s)) {
        window.openStationMenu(row->station(), row->moreButton(), {});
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
            qWarning("RADIOBIRD_DEBUG_OPEN: nothing called \"%s\"", qPrintable(step));
        }
        window.openPlace(MainWindow::Home);
    } else if (places.contains(what)) {
        window.openPlace(static_cast<int>(places.indexOf(what)));
    } else if (what == u"bar"_s) {
        if (data == nullptr || !data->apply(step)) {
            qWarning("RADIOBIRD_DEBUG_OPEN: no bar state \"%s\"", qPrintable(rest));
        }
    } else if (what == u"online"_s) {
        if (data == nullptr || !data->apply(step)) {
            qWarning("RADIOBIRD_DEBUG_OPEN: no online state \"%s\"", qPrintable(rest));
        }
    } else if (what == u"settings"_s) {
        window.openSettings();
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
    } else if (what == u"sort"_s && rest == u"open"_s) {
        window.resultsPage()->sort()->showPopup();
    } else if (what == u"row"_s) {
        openRow(window, rest);
    } else if (what == u"wait"_s) {
        return;
    } else {
        qWarning("RADIOBIRD_DEBUG_OPEN: nothing called \"%s\"", qPrintable(step));
    }
}

void grab(MainWindow& window, const QString& file)
{
    const QStringList faults = tk::ui::testing::allFaults(&window);
    for (const QString& fault : faults) {
        qWarning("fault: %s", qPrintable(fault));
    }
    QPixmap picture = window.grab();
    QPainter p(&picture);
    // A menu is a window of its own (with its shadow, the window holding it): drawn over the
    // window where it stands.
    for (QWidget* top : QApplication::topLevelWidgets()) {
        if (top != &window && top->isVisible() && top->windowType() == Qt::Popup) {
            p.drawPixmap(window.mapFromGlobal(top->mapToGlobal(QPoint())), top->grab());
        }
    }
    p.end();
    const bool saved = picture.save(file);
    QCoreApplication::exit(saved ? 0 : 3);
}

void run(MainWindow* window, ui::model::FakeData* data, QStringList steps)
{
    if (steps.isEmpty()) {
        const QString file = qEnvironmentVariable("RADIOBIRD_DEBUG_GRAB");
        if (!file.isEmpty()) {
            bool given = false;
            const int ms = qEnvironmentVariableIntValue("RADIOBIRD_DEBUG_GRAB_MS", &given);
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
    const QString theme = qEnvironmentVariable("RADIOBIRD_DEBUG_THEME");
    if (!theme.isEmpty()) {
        tk::ui::setTheme(theme == u"light"_s ? tk::ui::Theme::Light : tk::ui::Theme::Dark);
    }
    if (const double size = qEnvironmentVariable("RADIOBIRD_DEBUG_TEXT_SIZE").toDouble(); size > 0) {
        tk::ui::setTextSize(size);
    }
    if (qEnvironmentVariableIsSet("RADIOBIRD_DEBUG_GRAB")) {
        tk::ui::setAnimationsOff(true);
    }
}

void installDebugHooks(MainWindow& window, ui::model::FakeData* data)
{
    const QStringList size = qEnvironmentVariable("RADIOBIRD_DEBUG_WINDOW_SIZE").split(u'x');
    if (size.size() == 2) {
        window.resize(size.first().toInt(), size.last().toInt());
    }
    const QStringList steps = qEnvironmentVariable("RADIOBIRD_DEBUG_OPEN").split(u';', Qt::SkipEmptyParts);
    if (!steps.isEmpty() || qEnvironmentVariableIsSet("RADIOBIRD_DEBUG_GRAB")) {
        QTimer::singleShot(kStepMs, &window, [w = &window, data, steps] { run(w, data, steps); });
    }
}

} // namespace radiobird::app
