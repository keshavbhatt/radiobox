#include "app/start_watch.h"

#include "ui/pages/home_page.h"
#include "ui/parts/shelf.h"
#include "ui/parts/station_card.h"
#include "ui/shell/main_window.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QTimer>

#include <algorithm>

namespace radiobird::app {

namespace {

/// Started while the program is loaded, before main().
const QElapsedTimer& loadClock()
{
    static const QElapsedTimer clock = [] {
        QElapsedTimer c;
        c.start();
        return c;
    }();
    return clock;
}

[[maybe_unused]] const QElapsedTimer& kStarted = loadClock();

bool watching()
{
    return qEnvironmentVariableIntValue("RADIOBIRD_DEBUG_START") == 1;
}

bool homeUsable(const ui::MainWindow& window)
{
    const QList<ui::Shelf*> shelves = window.homePage()->shelves();
    int stationShelves = 0;
    for (const ui::Shelf* shelf : shelves) {
        const QList<ui::StationCard*> cards = shelf->cards();
        if (cards.isEmpty()) {
            continue;
        }
        ++stationShelves;
        if (std::ranges::none_of(cards, [](const ui::StationCard* c) { return c->station().isValid(); })) {
            return false;
        }
    }
    // Every shelf of stations shows them; the styles' shelf of a first start has none.
    const auto wanted = shelves.size() - (window.homePage()->isFirstStart() ? 1 : 0);
    return stationShelves > 0 && stationShelves == wanted && window.homePage()->isVisible();
}

class FirstPaint : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Paint) {
            watched->removeEventFilter(this);
            markStart("first paint");
            deleteLater();
        }
        return false;
    }
};

} // namespace

void markStart(const char* step)
{
    if (watching()) {
        qInfo("start: %s at %lld ms", step, loadClock().elapsed());
    }
}

void watchStart(ui::MainWindow& window)
{
    if (!watching()) {
        return;
    }
    markStart("window made");
    window.installEventFilter(new FirstPaint(&window));
    auto* poll = new QTimer(&window);
    poll->setInterval(2);
    QObject::connect(poll, &QTimer::timeout, &window, [poll, &window] {
        if (homeUsable(window)) {
            poll->stop();
            poll->deleteLater();
            markStart("Home usable");
            if (qEnvironmentVariableIntValue("RADIOBIRD_DEBUG_START_QUIT") == 1) {
                QTimer::singleShot(200, qApp, &QCoreApplication::quit);
            }
        }
    });
    poll->start();
}

} // namespace radiobird::app
