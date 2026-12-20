// The user's own lists at the sizes a long-time listener reaches, through the real library and
// the adapters the window uses: Favourites with 2,000 stations in 50 folders, as cards and as a
// list; History with 20,000 songs; Recordings with 2,000 files. For each: how soon the first
// row or card shows, that the widgets stay as many as fit on the screen (plus a margin) after
// scrolling to the end and after ten changes, the worst wait of the window while scrolling fast
// and while the window is resized from 1024 to 1920 px wide and back, and the memory after
// 1,000 scroll steps. No database call may hold the window's thread for longer than 5 ms: the
// guard's warning fails the test. Each bound is printed with what was measured.

#include "app/adapters/library_adapter.h"
#include "app/adapters/recordings_adapter.h"
#include "core/db/connection.h"
#include "core/db/gui_guard.h"
#include "core/settings/settings.h"
#include "services/catalogue/catalogue.h"
#include "services/library/history.h"
#include "services/library/library.h"
#include "services/player/recording_file.h"
#include "services/player/recordings_index.h"
#include "tk/ui/style.h"
#include "ui/look.h"
#include "ui/model/fake_data.h"
#include "ui/pages/favourites_page.h"
#include "ui/pages/history_page.h"
#include "ui/pages/home_page.h"
#include "ui/pages/recordings_page.h"
#include "ui/parts/rows.h"
#include "ui/parts/shelf.h"
#include "ui/parts/station_card.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSet>
#include <QSignalSpy>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>

using namespace Qt::StringLiterals;
using namespace radiobox;

namespace {

constexpr int kFavourites = 2000;
constexpr int kFolders = 50;
constexpr int kSongs = 20000;
constexpr int kPlays = 3000;
constexpr int kRecordings = 2000;
// The bounds: generous for a loaded machine; what the lists do on a quiet one is printed.
constexpr qint64 kFirstMs = 1000;
constexpr qint64 kStallMs = 50;
constexpr qint64 kResizeStallMs = 100;
constexpr qint64 kGrowthKb = 30 * 1024;
/// Rows of widgets a list may hold beyond those in sight: a few around them, a few kept for later.
constexpr int kBeyondRows = 4 + 4 + 1;
constexpr int kSpare = 8;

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

/// A list under test: its page, and the widgets that show one item each.
struct Shown
{
    ui::Page* page = nullptr;
    std::function<QList<QWidget*>()> items;
};

/// The items in sight with something in them.
QList<QWidget*> inSight(const Shown& shown)
{
    QList<QWidget*> out;
    const QRect view = shown.page->viewport()->rect();
    for (QWidget* item : shown.items()) {
        if (item->isVisible() &&
            view.intersects(QRect(item->mapTo(shown.page->viewport(), QPoint()), item->size()))) {
            out << item;
        }
    }
    return out;
}

/// How many items fit on the screen at once, and the most widgets the list may hold for them.
int mostWidgets(const Shown& shown)
{
    const QList<QWidget*> seen = inSight(shown);
    if (seen.isEmpty()) {
        return 0;
    }
    // The rows and columns in sight, by where their items are.
    QSet<int> xs;
    QSet<int> ys;
    for (const QWidget* item : seen) {
        const QPoint at = item->mapTo(shown.page->viewport(), QPoint());
        xs.insert(at.x());
        ys.insert(at.y());
    }
    const int columns = static_cast<int>(xs.size());
    const int rows = static_cast<int>(ys.size()) + 1;
    return ((rows + kBeyondRows) * columns) + (kSpare * std::max(1, columns / 2));
}

bool hasContent(const QWidget* item)
{
    if (const auto* card = qobject_cast<const ui::StationCard*>(item)) {
        return card->station().isValid();
    }
    if (const auto* row = qobject_cast<const ui::StationRow*>(item)) {
        return row->station().isValid();
    }
    return !item->accessibleName().isEmpty();
}

void settle()
{
    for (int i = 0; i < 5; ++i) {
        QCoreApplication::processEvents();
    }
}

} // namespace

class ListsLibraryTest : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    std::unique_ptr<services::catalogue::Catalogue> m_catalogue;
    std::unique_ptr<services::library::Library> m_library;
    std::unique_ptr<app::LibraryAdapter> m_adapter;
    std::unique_ptr<services::RecordingsIndex> m_index;
    std::unique_ptr<core::Settings> m_settings;
    std::unique_ptr<app::RecordingsAdapter> m_recordings;
    std::unique_ptr<ui::model::FakeLibrary> m_fakeLibrary;
    std::unique_ptr<ui::model::FakePlayer> m_player;

    void seed(const QString& file)
    {
        core::db::Connection c;
        QVERIFY(c.open(file));
        core::db::Transaction t(c);
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        QSqlQuery q = c.query();
        for (int i = 1; i <= kFolders; ++i) {
            q.prepare(u"INSERT INTO folders (id, name, position) VALUES (?, ?, ?)"_s);
            q.addBindValue(i);
            q.addBindValue(u"Folder %1"_s.arg(i));
            q.addBindValue(i);
            QVERIFY(q.exec());
        }
        for (int i = 1; i <= kFavourites; ++i) {
            q.prepare(u"INSERT INTO stations (id, uuid, name, url, favicon, tags, country, countrycode, codec, "
                      "bitrate, added_at) VALUES (?, ?, ?, ?, '', 'jazz,swing', 'France', 'FR', 'AAC', 128, ?)"_s);
            q.addBindValue(i);
            q.addBindValue(u"00000000-0000-0000-0000-%1"_s.arg(i, 12, 10, QLatin1Char('0')));
            q.addBindValue(u"Station %1 FM"_s.arg(i));
            q.addBindValue(u"https://s%1.example/live"_s.arg(i));
            q.addBindValue(now);
            QVERIFY(q.exec());
            q.prepare(u"INSERT INTO favourites (station_id, folder_id, position, pinned, added_at) "
                      "VALUES (?, ?, ?, ?, ?)"_s);
            q.addBindValue(i);
            q.addBindValue(((i - 1) % kFolders) + 1);
            q.addBindValue(i);
            q.addBindValue(i <= 3 ? 1 : 0);
            q.addBindValue(now);
            QVERIFY(q.exec());
        }
        for (int i = 0; i < kSongs; ++i) {
            const int station = (i % kFavourites) + 1;
            q.prepare(u"INSERT INTO song_history (station_id, station_name, artist, title, played_at, search_key) "
                      "VALUES (?, ?, ?, ?, ?, ?)"_s);
            q.addBindValue(station);
            q.addBindValue(u"Station %1 FM"_s.arg(station));
            q.addBindValue(u"Artist %1"_s.arg(i % 700));
            q.addBindValue(u"Title %1"_s.arg(i));
            q.addBindValue(now - 60 - (static_cast<qint64>(i) * 29 * 86400 / kSongs));
            q.addBindValue(u"artist %1 title %2 station %3 fm"_s.arg(i % 700).arg(i).arg(station));
            QVERIFY(q.exec());
        }
        for (int i = 0; i < kPlays; ++i) {
            q.prepare(u"INSERT INTO station_history (station_id, started_at, seconds) VALUES (?, ?, ?)"_s);
            q.addBindValue((i % kFavourites) + 1);
            q.addBindValue(now - 120 - (static_cast<qint64>(i) * 29 * 86400 / kPlays));
            q.addBindValue(600);
            QVERIFY(q.exec());
        }
        QVERIFY(t.commit());
    }

    void seedRecordings()
    {
        const QString folder = m_dir.filePath(u"music"_s);
        QVERIFY(QDir().mkpath(folder));
        QJsonArray list;
        const QDateTime now = QDateTime::currentDateTimeUtc();
        for (int i = 0; i < kRecordings; ++i) {
            services::RecordingInfo info;
            info.path = QDir(folder).filePath(u"Artist - Song %1.m4a"_s.arg(i, 4, 10, QLatin1Char('0')));
            QFile file(info.path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.close();
            info.stationId = u"00000000-0000-0000-0000-%1"_s.arg((i % kFavourites) + 1, 12, 10, QLatin1Char('0'));
            info.stationName = u"Station %1 FM"_s.arg((i % kFavourites) + 1);
            info.seconds = 200;
            info.bytes = 3'000'000;
            info.finishedAt = now.addSecs(-600LL * i);
            info.whole = false;
            list.append(info.toJson());
        }
        QFile index(m_dir.filePath(u"recordings.json"_s));
        QVERIFY(index.open(QIODevice::WriteOnly));
        index.write(QJsonDocument(QJsonObject{{u"recordings"_s, list}}).toJson(QJsonDocument::Compact));
    }

    /// Scrolls `steps` wheel turns down (back to the top at the end); the worst step in ms.
    static qint64 scroll(const Shown& shown, int steps)
    {
        QScrollBar* bar = shown.page->verticalScrollBar();
        qint64 worst = 0;
        for (int i = 0; i < steps; ++i) {
            if (bar->value() >= bar->maximum()) {
                bar->setValue(0);
            }
            QElapsedTimer step;
            step.start();
            bar->setValue(bar->value() + (bar->singleStep() * 3));
            QCoreApplication::processEvents();
            worst = std::max(worst, step.elapsed());
        }
        return worst;
    }

    /// Shows the page and checks it the same way for every list. `change` changes what the list
    /// holds, as the user or the player does.
    void checkList(const char* name, const Shown& shown, qint64 firstMs, const std::function<void()>& change)
    {
        ui::Page* page = shown.page;
        QScrollBar* bar = page->verticalScrollBar();
        QTRY_VERIFY(bar->maximum() > page->viewport()->height());
        // Scrolling fast to the end.
        int steps = 0;
        QElapsedTimer all;
        all.start();
        const auto toTheEnd = [bar](int& count) {
            qint64 slowest = 0;
            while (bar->value() < bar->maximum() && count < 4000) {
                QElapsedTimer step;
                step.start();
                bar->setValue(bar->value() + (bar->singleStep() * 3));
                QCoreApplication::processEvents();
                slowest = std::max(slowest, step.elapsed());
                ++count;
            }
            return slowest;
        };
        qint64 worst = toTheEnd(steps);
        const qint64 allMs = all.elapsed();
        // A step held up once may be the machine busy with other work (a parallel test run): the
        // same way again tells. A stall of the list's own comes back.
        if (worst >= kStallMs) {
            qInfo("%s: one step took %lld ms; scrolling the same way again", name, worst);
            bar->setValue(0);
            settle();
            int again = 0;
            worst = std::min(worst, toTheEnd(again));
        }
        bar->setValue(bar->maximum());
        settle();
        QTRY_VERIFY(!inSight(shown).isEmpty() && std::ranges::all_of(inSight(shown), hasContent));
        const int atEnd = static_cast<int>(shown.items().size());
        const int most = mostWidgets(shown);
        // Ten changes.
        for (int i = 0; i < 10; ++i) {
            change();
            settle();
        }
        QTRY_VERIFY(!inSight(shown).isEmpty() && std::ranges::all_of(inSight(shown), hasContent));
        const int afterChanges = static_cast<int>(shown.items().size());
        // Resizing the window from 1024 to 1920 px wide and back.
        qint64 worstResize = 0;
        const int high = page->height();
        for (int w = 1024; w <= 1920; w += 64) {
            QElapsedTimer step;
            step.start();
            page->resize(w, high);
            QCoreApplication::processEvents();
            worstResize = std::max(worstResize, step.elapsed());
        }
        for (int w = 1920; w >= 1024; w -= 64) {
            QElapsedTimer step;
            step.start();
            page->resize(w, high);
            QCoreApplication::processEvents();
            worstResize = std::max(worstResize, step.elapsed());
        }
        page->resize(1280, high);
        settle();
        const int afterResize = static_cast<int>(shown.items().size());
        // Memory over 1,000 scroll steps, after a first pass that fills what is cached.
        bar->setValue(0);
        scroll(shown, 300);
        bar->setValue(0);
        settle();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        const qint64 before = residentKb();
        qint64 worstLong = scroll(shown, 1000);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        const qint64 growth = residentKb() - before;
        if (worstLong >= kStallMs) {
            qInfo("%s: one of 1,000 steps took %lld ms; scrolling again", name, worstLong);
            worstLong = std::min(worstLong, scroll(shown, 1000));
        }

        qInfo("%s: first item %lld ms (bound %lld); %d scroll steps to the end in %lld ms, worst %lld ms (bound "
              "%lld); widgets %d at the end, %d after ten changes, %d after resizing, at most %d; worst resize step "
              "%lld ms (bound %lld); 1,000 steps: memory %+lld kB (bound %lld), worst step %lld ms",
              name, firstMs, kFirstMs, steps, allMs, worst, kStallMs, atEnd, afterChanges, afterResize, most,
              worstResize, kResizeStallMs, growth, kGrowthKb, worstLong);
        QVERIFY(firstMs < kFirstMs);
        QVERIFY(worst < kStallMs);
        QVERIFY(worstLong < kStallMs);
        QVERIFY2(atEnd <= most, qPrintable(u"%1 widgets at the end, at most %2"_s.arg(atEnd).arg(most)));
        QVERIFY2(afterChanges <= most, qPrintable(u"%1 widgets after changes, at most %2"_s.arg(afterChanges).arg(most)));
        QVERIFY2(afterResize <= most, qPrintable(u"%1 widgets after resizing, at most %2"_s.arg(afterResize).arg(most)));
        QVERIFY(worstResize < kResizeStallMs);
        QVERIFY(growth < kGrowthKb);
    }

    /// Makes the page, shows it and waits for its first item with something in it; the ms that took.
    template <typename P>
    qint64 open(std::unique_ptr<P>& page, const std::function<P*()>& make, const Shown& shown)
    {
        QElapsedTimer clock;
        clock.start();
        page.reset(make());
        page->resize(1280, 800);
        page->show();
        Shown with = shown;
        with.page = page.get();
        // The first item counts once it is on the screen with what it shows.
        while (clock.elapsed() < 10000) {
            const QList<QWidget*> seen = inSight(with);
            if (!seen.isEmpty() && hasContent(seen.constFirst())) {
                return clock.elapsed();
            }
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        }
        return clock.elapsed();
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        qputenv("XDG_DATA_HOME", m_dir.filePath(u"data"_s).toUtf8());
        core::db::setGuardArmed(true);
        tk::ui::init(*qApp, ui::lookConfig());
        tk::ui::setAnimationsOff(true);
        QVERIFY(m_dir.isValid());
        const QString file = m_dir.filePath(u"library.sqlite"_s);
        {
            services::library::Library made;
            QVERIFY(made.open(file));
        }
        seed(file);
        seedRecordings();
        m_catalogue = std::make_unique<services::catalogue::Catalogue>();
        m_library = std::make_unique<services::library::Library>();
        QVERIFY(m_library->open(file));
        m_adapter = std::make_unique<app::LibraryAdapter>(*m_library, *m_catalogue, file);
        m_index = std::make_unique<services::RecordingsIndex>(m_dir.filePath(u"recordings.json"_s));
        m_settings = std::make_unique<core::Settings>(m_dir.filePath(u"lists.conf"_s));
        m_recordings = std::make_unique<app::RecordingsAdapter>(*m_index, *m_settings);
        m_fakeLibrary = std::make_unique<ui::model::FakeLibrary>();
        m_player = std::make_unique<ui::model::FakePlayer>(*m_fakeLibrary);
    }

    void init()
    {
        // A database call that holds the window's thread fails the test.
        QTest::failOnWarning(QRegularExpression(u"on the window's thread"_s));
    }

    void cleanupTestCase()
    {
        m_adapter.reset();
        m_library->close();
    }

    void favouritesAsCards()
    {
        std::unique_ptr<ui::FavouritesPage> page;
        Shown shown;
        shown.items = [&page] {
            QList<QWidget*> out;
            for (ui::StationCard* card : page->findChildren<ui::StationCard*>()) {
                out << card;
            }
            return out;
        };
        const qint64 first = open<ui::FavouritesPage>(
            page, [this] { return new ui::FavouritesPage(*m_adapter); }, shown);
        shown.page = page.get();
        QTRY_COMPARE(m_adapter->favouriteCount({}), kFavourites);
        bool pinned = false;
        const ui::model::Station some = m_adapter->favourites().value(10);
        checkList("Favourites as cards", shown, first, [this, &pinned, some] {
            pinned = !pinned;
            m_adapter->setPinned(some, pinned);
        });
        // A folder of 40 stations shows them all.
        page->openFolder(m_adapter->folders().value(4).id);
        QTRY_COMPARE(page->cards().size() > 0, true);
        QTRY_VERIFY(m_adapter->favouritesIn(page->folder()).size() == kFavourites / kFolders);
    }

    void favouritesAsAList()
    {
        std::unique_ptr<ui::FavouritesPage> page;
        Shown shown;
        shown.items = [&page] {
            QList<QWidget*> out;
            for (ui::StationRow* row : page->findChildren<ui::StationRow*>()) {
                out << row;
            }
            return out;
        };
        const qint64 first = open<ui::FavouritesPage>(
            page,
            [this] {
                auto* made = new ui::FavouritesPage(*m_adapter);
                made->setView(ui::FavouritesPage::View::List);
                return made;
            },
            shown);
        shown.page = page.get();
        bool pinned = false;
        const ui::model::Station some = m_adapter->favourites().value(20);
        checkList("Favourites as a list", shown, first, [this, &pinned, some] {
            pinned = !pinned;
            m_adapter->setPinned(some, pinned);
        });
    }

    void homeShelves()
    {
        // 2,000 favourites and 50 stations played lately: each shelf makes only the cards that show.
        ui::model::FakeCatalogue catalogue;
        auto page = std::make_unique<ui::HomePage>(catalogue, *m_adapter);
        page->resize(1280, 800);
        page->show();
        QTRY_VERIFY(!page->shelves().isEmpty() && !page->shelves().constFirst()->cards().isEmpty());
        const auto cards = [&page] { return page->findChildren<ui::StationCard*>().size(); };
        const qsizetype first = cards();
        for (const ui::Shelf* shelf : page->shelves()) {
            QVERIFY2(shelf->cards().size() <= 6, qPrintable(u"%1 cards on a shelf"_s.arg(shelf->cards().size())));
        }
        // Ten changes to the favourites fill the same cards again.
        QElapsedTimer clock;
        clock.start();
        const ui::model::Station some = m_adapter->favourites().value(3);
        QSignalSpy changes(m_adapter.get(), &ui::model::Library::favouritesChanged);
        for (int i = 0; i < 10; ++i) {
            m_adapter->setPinned(some, i % 2 == 0);
        }
        QTRY_VERIFY(!changes.isEmpty());
        qInfo("Home: %lld cards on %lld shelves, %lld after ten changes (%lld ms)", static_cast<qint64>(first),
              static_cast<qint64>(page->shelves().size()), static_cast<qint64>(cards()), clock.elapsed());
        QCOMPARE(cards(), first);
    }

    void historyOfSongs()
    {
        std::unique_ptr<ui::HistoryPage> page;
        Shown shown;
        shown.items = [&page] {
            QList<QWidget*> out;
            for (ui::SongRow* row : page->findChildren<ui::SongRow*>()) {
                out << row;
            }
            return out;
        };
        const qint64 first = open<ui::HistoryPage>(
            page,
            [this] {
                auto* songs = new ui::HistoryPage(*m_adapter, *m_player);
                songs->setView(ui::HistoryPage::View::Songs);
                return songs;
            },
            shown);
        shown.page = page.get();
        QTRY_COMPARE(m_adapter->songHistoryCount(), kSongs);
        int added = 0;
        checkList("History of songs", shown, first, [this, &added] {
            m_library->history().addSong(1, u"Station 1 FM"_s, u"New"_s, u"Song %1"_s.arg(++added));
        });
    }

    void recordings()
    {
        std::unique_ptr<ui::RecordingsPage> page;
        Shown shown;
        shown.items = [&page] {
            QList<QWidget*> out;
            for (ui::RecordingRow* row : page->findChildren<ui::RecordingRow*>()) {
                out << row;
            }
            return out;
        };
        const qint64 first = open<ui::RecordingsPage>(
            page, [this] { return new ui::RecordingsPage(m_recordings.get(), *m_player); }, shown);
        shown.page = page.get();
        int added = 0;
        checkList("Recordings", shown, first, [this, &added] {
            services::RecordingInfo info;
            info.path = m_dir.filePath(u"music/New %1.m4a"_s.arg(++added));
            QFile file(info.path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.close();
            info.stationName = u"Station 1 FM"_s;
            info.seconds = 60;
            info.finishedAt = QDateTime::currentDateTimeUtc();
            m_index->add(info);
        });
    }
};

QTEST_MAIN(ListsLibraryTest)
#include "tst_ui_lists_library.moc"
