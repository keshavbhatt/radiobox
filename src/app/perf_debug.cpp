#include "app/perf_debug.h"

#include "tk/ui/style.h"
#include "ui/pages/results_page.h"
#include "ui/shell/main_window.h"
#include "ui/shell/top_bar.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QHash>
#include <QKeyEvent>
#include <QLineEdit>
#include <QTimer>

// The heap's numbers and giving memory back are glibc's; elsewhere the census counts objects only.
#ifdef __GLIBC__
#include <malloc.h>
#endif

#include <algorithm>
#include <memory>

using namespace Qt::StringLiterals;

namespace radiobox::app {

namespace {

/// Where a timer event went: the object, its name, and the object that holds it.
QString describe(const QObject* object)
{
    QString text = QString::fromLatin1(object->metaObject()->className());
    if (!object->objectName().isEmpty()) {
        text += u'(' + object->objectName() + u')';
    }
    if (const QObject* parent = object->parent()) {
        text += u" in "_s + QString::fromLatin1(parent->metaObject()->className());
        if (!parent->objectName().isEmpty()) {
            text += u'(' + parent->objectName() + u')';
        }
    }
    return text;
}

class TimerCensus : public QObject
{
public:
    explicit TimerCensus(int seconds)
        : QObject(qApp)
        , m_seconds(seconds)
    {
        qApp->installEventFilter(this);
        m_clock.start();
        m_report.setInterval(seconds * 1000);
        connect(&m_report, &QTimer::timeout, this, &TimerCensus::report);
        m_report.start();
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Timer && watched != &m_report) {
            ++m_counts[describe(watched)];
        }
        return false;
    }

private:
    void report()
    {
        QList<std::pair<int, QString>> sorted;
        int all = 0;
        for (auto it = m_counts.cbegin(); it != m_counts.cend(); ++it) {
            sorted.append({it.value(), it.key()});
            all += it.value();
        }
        std::ranges::sort(sorted, std::greater<>());
        qInfo("timers: %.2f/s in all over %d s", double(all) / m_seconds, m_seconds);
        for (const auto& [count, what] : std::as_const(sorted)) {
            qInfo("timers: %6.2f/s %s", double(count) / m_seconds, qPrintable(what));
        }
        m_counts.clear();
    }

    int m_seconds;
    QElapsedTimer m_clock;
    QTimer m_report;
    QHash<QString, int> m_counts;
};

/// The whole window painted now, as the next frame would be.
qint64 paintNow(ui::MainWindow& window)
{
    QElapsedTimer clock;
    clock.start();
    QCoreApplication::sendPostedEvents();
    window.repaint();
    return clock.elapsed();
}

void report(const QString& what, qint64 work, qint64 paint)
{
    qInfo("perf: %s: %lld ms work + %lld ms paint = %lld ms", qPrintable(what), work, paint, work + paint);
}

/// Waits for the results to stop reading, then paints and reports from `clock`. The timers are the
/// window's, so they end with it.
void whenRead(ui::MainWindow& window, const QString& text, const std::shared_ptr<QElapsedTimer>& clock,
              qint64 worstKey)
{
    ui::MainWindow* const shown = &window;
    ui::ResultsPage* const results = window.resultsPage();
    auto* poll = new QTimer(&window);
    poll->setInterval(1);
    QObject::connect(poll, &QTimer::timeout, &window, [shown, results, poll, text, clock, worstKey] {
        if (results->isReading() && clock->elapsed() < 10000) {
            return;
        }
        poll->stop();
        poll->deleteLater();
        const qint64 read = clock->elapsed();
        const qint64 paint = paintNow(*shown);
        qInfo("perf: typed \"%s\": results read %lld ms after the last key, painted at %lld ms; %d rows (%s); "
              "worst key %lld ms",
              qPrintable(text), read, read + paint, results->rowCount(), qPrintable(results->countText()),
              worstKey);
    });
    poll->start();
}

void typeText(ui::MainWindow& window, const QString& text)
{
    QLineEdit* field = window.topBar()->search();
    field->setFocus(Qt::OtherFocusReason);
    auto worst = std::make_shared<qint64>(0);
    ui::MainWindow* const shown = &window;
    for (qsizetype i = 0; i < text.size(); ++i) {
        QTimer::singleShot(int(i) * 150, &window, [shown, field, text, i, worst] {
            const QString letter = text.mid(i, 1);
            auto clock = std::make_shared<QElapsedTimer>();
            clock->start();
            QKeyEvent press(QEvent::KeyPress, 0, Qt::NoModifier, letter);
            QApplication::sendEvent(field, &press);
            QKeyEvent release(QEvent::KeyRelease, 0, Qt::NoModifier, letter);
            QApplication::sendEvent(field, &release);
            const qint64 work = clock->elapsed();
            const qint64 paint = paintNow(*shown);
            *worst = std::max(*worst, work + paint);
            if (i == text.size() - 1) {
                whenRead(*shown, text, clock, *worst);
            }
        });
    }
}

QList<QString> idsInSight(const ui::ResultsPage& results)
{
    QList<QString> ids;
    for (int i = 0; i < std::min(results.rowCount(), 30); ++i) {
        ids << results.stationAt(i).id;
    }
    return ids;
}

void watchOnline(ui::MainWindow& window)
{
    ui::ResultsPage* results = window.resultsPage();
    const QList<QString> before = idsInSight(*results);
    const int rows = results->rowCount();
    auto clock = std::make_shared<QElapsedTimer>();
    clock->start();
    auto* poll = new QTimer(&window);
    poll->setInterval(20);
    QObject::connect(poll, &QTimer::timeout, &window, [results, poll, before, rows, clock] {
        if (results->rowCount() == rows && clock->elapsed() < 15000) {
            return;
        }
        poll->stop();
        poll->deleteLater();
        const QList<QString> after = idsInSight(*results);
        qInfo("perf: online: %d rows became %d after %lld ms; the first %lld rows %s", rows, results->rowCount(),
              clock->elapsed(), static_cast<long long>(before.size()),
              after.mid(0, before.size()) == before ? "stayed in place" : "MOVED");
    });
    poll->start();
}

void census()
{
    qsizetype objects = 0;
    qsizetype widgets = 0;
    for (QWidget* top : QApplication::topLevelWidgets()) {
        objects += top->findChildren<QObject*>().size() + 1;
        widgets += top->findChildren<QWidget*>().size() + 1;
    }
    objects += qApp->findChildren<QObject*>().size();
#ifdef __GLIBC__
    const struct mallinfo2 heap = mallinfo2();
    qInfo("perf: census: %lld objects (%lld widgets) under the windows and the application; heap in use %zu kB, "
          "mapped %zu kB, free in the heap %zu kB",
          static_cast<long long>(objects), static_cast<long long>(widgets), heap.uordblks / 1024,
          heap.hblkhd / 1024, heap.fordblks / 1024);
#else
    qInfo("perf: census: %lld objects (%lld widgets) under the windows and the application",
          static_cast<long long>(objects), static_cast<long long>(widgets));
#endif
}

} // namespace

void installTimerCensus()
{
    if (const int seconds = qEnvironmentVariableIntValue("RADIOBOX_DEBUG_TIMERS"); seconds > 0) {
        new TimerCensus(seconds);
    }
}

bool openPerfStep(ui::MainWindow& window, const QString& what)
{
    const QString name = what.section(u'=', 0, 0);
    const QString value = what.section(u'=', 1);
    QElapsedTimer clock;
    if (name == u"type"_s) {
        typeText(window, value);
    } else if (name == u"list"_s) {
        // Every station in an order (votes, trending, popular, name), as Show all opens it.
        ui::model::SearchQuery query;
        query.sort = value == u"votes"_s      ? ui::model::Sort::Votes
                     : value == u"trending"_s ? ui::model::Sort::Trending
                     : value == u"name"_s     ? ui::model::Sort::Name
                                              : ui::model::Sort::Popular;
        if (value.startsWith(u"country:"_s)) {
            // A country's stations, most played first, as Home's Show all beside Popular in opens them.
            query.country = value.section(u':', 1);
            query.sort = ui::model::Sort::Popular;
        }
        auto started = std::make_shared<QElapsedTimer>();
        started->start();
        window.openResults(query);
        whenRead(window, u"all by "_s + value, started, 0);
    } else if (name == u"place"_s) {
        clock.start();
        window.openPlace(value.toInt());
        const qint64 work = clock.elapsed();
        report(u"place "_s + value, work, paintNow(window));
    } else if (name == u"settings"_s) {
        clock.start();
        window.openSettings();
        const qint64 work = clock.elapsed();
        report(u"settings"_s, work, paintNow(window));
    } else if (name == u"theme"_s) {
        clock.start();
        tk::ui::setTheme(value == u"light"_s ? tk::ui::Theme::Light : tk::ui::Theme::Dark);
        const qint64 work = clock.elapsed();
        report(u"theme "_s + value, work, paintNow(window));
    } else if (name == u"themes"_s) {
        // Light and dark in turn, `value` times, for a profiler to look at.
        clock.start();
        for (int i = 0; i < value.toInt(); ++i) {
            tk::ui::setTheme(i % 2 == 0 ? tk::ui::Theme::Light : tk::ui::Theme::Dark);
            paintNow(window);
        }
        qInfo("perf: %d theme changes in %lld ms", value.toInt(), clock.elapsed());
        // The style sheets alone, to tell their part from the rest.
        tk::ui::setTheme(tk::ui::Theme::Light);
        const QString light = qApp->styleSheet();
        tk::ui::setTheme(tk::ui::Theme::Dark);
        const QString dark = qApp->styleSheet();
        clock.start();
        for (int i = 0; i < value.toInt(); ++i) {
            qApp->setStyleSheet(i % 2 == 0 ? light : dark);
            paintNow(window);
        }
        qInfo("perf: %d style sheet changes alone in %lld ms", value.toInt(), clock.elapsed());
    } else if (name == u"online-watch"_s) {
        watchOnline(window);
    } else if (name == u"census"_s) {
        census();
    } else if (name == u"trim"_s) {
#ifdef __GLIBC__
        malloc_trim(0);
#endif
        census();
    } else {
        return false;
    }
    return true;
}

} // namespace radiobox::app
