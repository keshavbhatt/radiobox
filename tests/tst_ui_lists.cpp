// The results list over a station list as big as the real one (64,000 stations), through the
// real catalogue and its adapter: how soon the first rows show, that the rows stay as many as
// fit on the screen whatever happens, that no step of a fast scroll or a play holds the window
// up, and that scrolling for long keeps the memory flat. Each bound is printed with what was
// measured.

#include "app/adapters/catalogue_adapter.h"
#include "catalogue_test_data.h"
#include "core/db/connection.h"
#include "core/db/gui_guard.h"
#include "services/catalogue/catalogue.h"
#include "services/catalogue/catalogue_schema.h"
#include "services/catalogue/catalogue_writer.h"
#include "tk/ui/style.h"
#include "ui/look.h"
#include "ui/model/fake_data.h"
#include "ui/pages/home_page.h"
#include "ui/pages/results_page.h"
#include "ui/parts/shelf.h"
#include "ui/parts/station_card.h"
#include "ui/parts/choice_box.h"
#include "ui/parts/recycle_list.h"
#include "ui/parts/rows.h"

#include <QApplication>
#include <QRegularExpression>
#include <QElapsedTimer>
#include <QFile>
#include <QScrollBar>
#include <QSet>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <memory>

using namespace Qt::StringLiterals;
using namespace radiobox;
namespace cat = services::catalogue;

namespace {

constexpr int kStations = 64000;
// The bounds. Generous for a loaded machine; what the list does on a quiet one is printed.
constexpr qint64 kFirstRowsMs = 2000;
constexpr qint64 kScrollStepMs = 50;
constexpr qint64 kClickMs = 30;
constexpr qint64 kGrowthKb = 30 * 1024;
// Rows the list may hold beyond those in sight: a few around them and a few kept for later.
constexpr int kBeyondSight = 4 + 4 + 1 + 8;

/// The memory the process holds, in kB; -1 where it cannot be read.
qint64 residentKb()
{
    QFile status(u"/proc/self/status"_s);
    if (!status.open(QIODevice::ReadOnly)) {
        return -1;
    }
    for (const QByteArray& line : status.readAll().split('\n')) {
        if (line.startsWith("VmRSS:")) {
            return line.mid(6).trimmed().split(' ').value(0).toLongLong();
        }
    }
    return -1;
}

} // namespace

class ListsTest : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    std::unique_ptr<cat::Catalogue> m_catalogue;
    std::unique_ptr<app::CatalogueAdapter> m_adapter;
    std::unique_ptr<ui::model::FakeLibrary> m_library;
    std::unique_ptr<ui::ResultsPage> m_page;

    [[nodiscard]] QList<ui::StationRow*> shownRows() const
    {
        QList<ui::StationRow*> shown;
        for (ui::StationRow* row : m_page->findChildren<ui::StationRow*>()) {
            if (row->isVisible()) {
                shown << row;
            }
        }
        return shown;
    }

    /// The rows the page can show at once.
    [[nodiscard]] int sightRows() const
    {
        const QRect first = m_page->list()->rowRect(0);
        const int step = m_page->list()->rowRect(1).top() - first.top();
        return (m_page->viewport()->height() / std::max(1, step)) + 2;
    }

    /// Every row in sight is one widget, shown, with a place of its own.
    void checkOneWidgetPerRow()
    {
        const QList<ui::StationRow*> shown = shownRows();
        QCOMPARE(shown.size(), m_page->list()->rowsInSight().size());
        QSet<int> tops;
        for (const ui::StationRow* row : shown) {
            QVERIFY2(!tops.contains(row->y()), "two rows in one place");
            tops.insert(row->y());
        }
        QVERIFY2(m_page->list()->madeRows() <= sightRows() + kBeyondSight,
                 qPrintable(u"%1 rows made for %2 in sight"_s.arg(m_page->list()->madeRows()).arg(sightRows())));
    }

    /// The list's height and the scroll bar's range follow its rows: the page lays itself out
    /// a moment after the rows are counted, in the event loop.
    bool extentSet() const
    {
        const ui::RecycleList* list = m_page->list();
        const QScrollBar* bar = m_page->verticalScrollBar();
        const int tall = list->sizeHint().height();
        const int bottom = list->mapTo(m_page->widget(), QPoint(0, tall)).y();
        return list->height() >= tall && bar->maximum() >= bottom - m_page->viewport()->height();
    }

    /// The first page answered, its rows filled and the list as long as its rows.
    void waitForRows()
    {
        QTRY_VERIFY(!m_page->isReading());
        QTRY_VERIFY(m_page->row(0) != nullptr && m_page->row(0)->station().isValid());
        QTRY_VERIFY(extentSet());
    }

    void scrollBy(int steps, qint64* worst)
    {
        QScrollBar* bar = m_page->verticalScrollBar();
        for (int i = 0; i < steps; ++i) {
            QElapsedTimer step;
            step.start();
            bar->setValue(bar->value() + (bar->singleStep() * 3));
            QCoreApplication::processEvents();
            *worst = std::max(*worst, step.elapsed());
        }
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        tk::ui::init(*qApp, ui::lookConfig());
        QVERIFY(m_dir.isValid());
        const QString file = m_dir.filePath(u"catalogue.sqlite"_s);
        {
            core::db::Connection connection;
            QVERIFY(cat::schema::open(connection, file));
            cat::CatalogueWriter writer(connection);
            const cat::StationList list = testdata::generated(kStations);
            QVERIFY(writer.beginStage());
            for (qsizetype i = 0; i < list.size(); i += 2000) {
                QVERIFY(writer.stage(list.mid(i, 2000)));
            }
            QVERIFY(writer.commitStage(u"test"_s, QDateTime::currentDateTimeUtc()));
        }
        m_catalogue = std::make_unique<cat::Catalogue>();
        m_catalogue->setAutoRefresh(false);
        m_catalogue->start(file, m_dir.filePath(u"no-seed.json"_s));
        QTRY_VERIFY_WITH_TIMEOUT(m_catalogue->isReady(), 10000);
        m_adapter = std::make_unique<app::CatalogueAdapter>(*m_catalogue);
        m_adapter->setSearchFile(file);
        QTRY_VERIFY_WITH_TIMEOUT(m_adapter->hasOverview(), 10000);
        m_library = std::make_unique<ui::model::FakeLibrary>();
        // From here a database call that holds the window's thread fails the test.
        core::db::setGuardArmed(true);
        m_page = std::make_unique<ui::ResultsPage>(*m_adapter, *m_library);
        m_page->resize(1280, 800);
        m_page->show();
        QVERIFY(QTest::qWaitForWindowExposed(m_page.get()));
    }

    void init()
    {
        QTest::failOnWarning(QRegularExpression(u"on the window's thread"_s));
    }

    void cleanupTestCase()
    {
        m_page.reset();
        m_adapter.reset();
        m_catalogue->stop();
        m_catalogue.reset();
    }

    void firstRowsComeSoon()
    {
        ui::model::SearchQuery all;
        all.minBitrate = 64;
        QElapsedTimer clock;
        clock.start();
        m_page->setQuery(all);
        waitForRows();
        const qint64 ms = clock.elapsed();
        qInfo("first rows of %d stations after %lld ms (bound %lld)", m_page->rowCount(), ms, kFirstRowsMs);
        QCOMPARE(m_page->rowCount(), kStations);
        QVERIFY(ms < kFirstRowsMs);
        checkOneWidgetPerRow();
    }

    void scrollingToTheEndMakesNoRows()
    {
        waitForRows();
        QVERIFY(m_page->verticalScrollBar()->maximum() > 0);
        qint64 worst = 0;
        QElapsedTimer clock;
        clock.start();
        QScrollBar* bar = m_page->verticalScrollBar();
        int steps = 0;
        // Fast: a wheel turn at a time, far into the list, then to the end.
        while (steps < 1500 && bar->value() < bar->maximum()) {
            scrollBy(1, &worst);
            ++steps;
        }
        bar->setValue(bar->maximum());
        QCoreApplication::processEvents();
        qInfo("%d scroll steps in %lld ms, worst %lld ms (bound %lld); %d rows made for %d in sight", steps,
              clock.elapsed(), worst, kScrollStepMs, m_page->list()->madeRows(), sightRows());
        QVERIFY(worst < kScrollStepMs);
        const int last = m_page->rowCount() - 1;
        QTRY_VERIFY(m_page->row(last) != nullptr && m_page->row(last)->station().isValid());
        checkOneWidgetPerRow();
    }

    void refreshesKeepTheRows()
    {
        const int made = m_page->list()->madeRows();
        ui::ChoiceBox* sort = m_page->sort();
        for (int i = 0; i < 10; ++i) {
            sort->setCurrentIndex((sort->currentIndex() + 1) % sort->count());
            Q_EMIT sort->chosen();
            waitForRows();
            checkOneWidgetPerRow();
        }
        qInfo("after ten new orders: %d rows made (before %d)", m_page->list()->madeRows(), made);
        QVERIFY(m_page->list()->madeRows() <= made);
    }

    void aFilterLeavesNoRowBehind()
    {
        ui::ChoiceBox* country = m_page->filter(ui::model::ChoiceKind::Country);
        country->setCurrentIndex(1);
        Q_EMIT country->chosen();
        waitForRows();
        QVERIFY(m_page->rowCount() < kStations);
        checkOneWidgetPerRow();
        country->setCurrentIndex(0);
        Q_EMIT country->chosen();
        waitForRows();
        checkOneWidgetPerRow();
    }

    // Owner, 2026-12-20: Show all beside Popular in India, after the whole list, showed one row
    // of 721 until the sort was changed. The page settles shorter a moment after the count.
    void aShorterListFillsTheView()
    {
        ui::model::SearchQuery all;
        m_page->setQuery(all);
        waitForRows();
        const ui::model::Choice first = m_adapter->choices(ui::model::ChoiceKind::Country).constFirst();
        ui::model::SearchQuery country;
        country.country = first.key;
        m_page->setQuery(country);
        waitForRows();
        QVERIFY(m_page->rowCount() < kStations);
        const int fits = std::min(m_page->rowCount(), sightRows() - 2);
        QTRY_VERIFY2(m_page->list()->rowsInSight().size() >= fits,
                     qPrintable(u"%1 rows in sight, %2 fit"_s.arg(m_page->list()->rowsInSight().size()).arg(fits)));
        checkOneWidgetPerRow();
    }

    // Before the station list is read (the first start), Home shows no shelf heading over an
    // empty row; the shelves come once there are stations to put on them.
    void homeShowsNoEmptyShelf()
    {
        core::db::setGuardArmed(false);
        app::CatalogueAdapter fresh(*m_catalogue);
        ui::HomePage home(fresh, *m_library);
        home.resize(1280, 800);
        home.show();
        QVERIFY(!fresh.hasOverview());
        const auto noneEmpty = [&home] {
            for (const ui::Shelf* shelf : home.shelves()) {
                QVERIFY2(!shelf->cards().isEmpty(), "a shelf with no cards");
            }
        };
        noneEmpty();
        const auto before = home.shelves().size();
        QTRY_VERIFY_WITH_TIMEOUT(home.shelves().size() > before, 10000);
        noneEmpty();
        core::db::setGuardArmed(true);
    }

    void aPlayTouchesTwoRows()
    {
        QSignalSpy asked(m_page.get(), &ui::ResultsPage::playRequested);
        connect(m_page.get(), &ui::ResultsPage::playRequested, m_page.get(),
                [this](const ui::model::Station& station) { m_page->setPlaying(station.id); });
        waitForRows();
        m_page->verticalScrollBar()->setValue(0);
        QTRY_VERIFY(m_page->row(3) != nullptr && m_page->row(3)->station().isValid());
        const QMap<int, QWidget*> before = m_page->list()->rowsInSight();
        const int made = m_page->list()->madeRows();
        qint64 worst = 0;
        for (const int index : {1, 3}) {
            ui::StationRow* row = m_page->row(index);
            QElapsedTimer clock;
            clock.start();
            QTest::mouseClick(row, Qt::LeftButton, {}, row->rect().center());
            QCoreApplication::processEvents();
            worst = std::max(worst, clock.elapsed());
            QVERIFY(row->isCurrent());
        }
        qInfo("a click on a result and all it changes: %lld ms at worst (bound %lld)", worst, kClickMs);
        QCOMPARE(asked.size(), 2);
        QVERIFY(worst < kClickMs);
        QVERIFY(!m_page->row(1)->isCurrent());
        // The same widgets in the same places: the list was not made again.
        QCOMPARE(m_page->list()->rowsInSight(), before);
        QCOMPARE(m_page->list()->madeRows(), made);
        checkOneWidgetPerRow();
    }

    void longScrollingKeepsMemoryFlat()
    {
        if (residentKb() < 0) {
            QSKIP("the memory is read from /proc");
        }
        waitForRows();
        QScrollBar* bar = m_page->verticalScrollBar();
        QVERIFY(bar->maximum() > 0);
        bar->setValue(0);
        qint64 worst = 0;
        scrollBy(200, &worst);
        bar->setValue(0);
        QCoreApplication::processEvents();
        const qint64 start = residentKb();
        for (int i = 0; i < 1000; ++i) {
            if (bar->value() >= bar->maximum()) {
                bar->setValue(0);
            }
            scrollBy(1, &worst);
        }
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        const qint64 growth = residentKb() - start;
        qInfo("1,000 scroll steps: memory grew by %lld kB (bound %lld kB), worst step %lld ms", growth, kGrowthKb,
              worst);
        QVERIFY(growth < kGrowthKb);
        checkOneWidgetPerRow();
    }
};

QTEST_MAIN(ListsTest)
#include "tst_ui_lists.moc"
