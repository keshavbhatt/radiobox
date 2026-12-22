#include "catalogue_test_data.h"
#include "core/db/checkpointer.h"
#include "core/db/connection.h"
#include "services/library/history.h"
#include "services/library/library.h"

#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobox::services::library;
using radiobox::core::db::Connection;
using testdata::station;

class TestLibraryStore : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    int m_files = 0;

    QString newPath() { return m_dir.filePath(u"library-%1.sqlite"_s.arg(++m_files)); }

    static QStringList names(const QList<LibraryStation>& list)
    {
        QStringList result;
        for (const LibraryStation& s : list) {
            result << s.name;
        }
        return result;
    }

private Q_SLOTS:
    // Seen on CI: pinning a favourite held the window for 182 ms, the commit that filled the log
    // checkpointing it. A connection handed to a Checkpointer never checkpoints by itself; the
    // checkpointer moves the log into the file on its own thread.
    void checkpointsLeaveTheWindowsThread()
    {
        const QString path = newPath();
        radiobox::core::db::Connection connection;
        QVERIFY(connection.open(path));
        radiobox::core::db::Checkpointer checkpointer;
        QVERIFY(checkpointer.start(connection, std::chrono::hours(1)));
        QSqlQuery q = connection.query();
        QVERIFY(q.exec(u"PRAGMA wal_autocheckpoint"_s) && q.next());
        QCOMPARE(q.value(0).toInt(), 0);
        QVERIFY(connection.exec(u"CREATE TABLE t (v TEXT)"_s));
        for (int i = 0; i < 300; ++i) {
            QVERIFY(connection.exec(u"INSERT INTO t VALUES (hex(randomblob(500)))"_s));
        }
        // About 300 KB, all still in the log and not in the file until the checkpointer runs.
        const qint64 before = QFileInfo(path).size();
        checkpointer.checkpointNow();
        checkpointer.stop();
        QVERIFY2(QFileInfo(path).size() > before + 100 * 1024,
                 qPrintable(u"%1 -> %2"_s.arg(before).arg(QFileInfo(path).size())));
        q.clear();
        connection.close();
    }

    void migrations()
    {
        const QString path = newPath();
        {
            Connection c;
            QVERIFY(c.open(path));
            int steps = 0;
            const std::vector<radiobox::core::db::MigrationStep> two{
                [&steps](const Connection& db) {
                    ++steps;
                    return db.exec(u"CREATE TABLE a (x)"_s);
                },
                [&steps](const Connection& db) {
                    ++steps;
                    return db.exec(u"ALTER TABLE a ADD COLUMN y"_s);
                }};
            QVERIFY(radiobox::core::db::migrate(c, {two[0]}));
            QCOMPARE(c.userVersion(), 1);
            QVERIFY(radiobox::core::db::migrate(c, two)); // only the second step runs
            QCOMPARE(steps, 2);
            QCOMPARE(c.userVersion(), 2);
            QVERIFY(!radiobox::core::db::migrate(c, {two[0]})); // newer than this build: refused
            // A failing step leaves the version where it was.
            const std::vector<radiobox::core::db::MigrationStep> broken{
                two[0], two[1], [](const Connection& db) { return db.exec(u"CREATE TABLE a (x)"_s); }};
            QVERIFY(!radiobox::core::db::migrate(c, broken));
            QCOMPARE(c.userVersion(), 2);
        }
        Library library;
        const QString libraryPath = newPath();
        QVERIFY(library.open(libraryPath));
        QCOMPARE(library.connection().userVersion(), Library::kSchemaVersion);
        const qint64 id = library.addFavourite(station(u"u1"_s, u"Kept"_s));
        library.close();
        QVERIFY(library.open(libraryPath));
        QCOMPARE(library.station(id)->name, u"Kept"_s);
    }

    void favouritesOrderPinsAndFolders()
    {
        Library library;
        QVERIFY(library.open(newPath()));
        QSignalSpy changed(&library, &Library::favouritesChanged);
        const qint64 a = library.addFavourite(station(u"a"_s, u"Alpha"_s));
        const qint64 b = library.addFavourite(station(u"b"_s, u"Bravo"_s));
        const qint64 c = library.addFavourite(station(u"c"_s, u"Charlie"_s));
        const qint64 d = library.addFavourite(station(u"d"_s, u"Delta"_s));
        QVERIFY(a && b && c && d);
        QVERIFY(changed.count() >= 4);
        QCOMPARE(names(library.favourites()),
                 (QStringList{u"Alpha"_s, u"Bravo"_s, u"Charlie"_s, u"Delta"_s}));
        QVERIFY(library.isFavouriteUuid(u"c"_s));

        QVERIFY(library.moveFavourite(d, 0));
        QCOMPARE(names(library.favourites()),
                 (QStringList{u"Delta"_s, u"Alpha"_s, u"Bravo"_s, u"Charlie"_s}));
        QVERIFY(library.moveDown(d));
        QVERIFY(library.moveUp(c));
        QCOMPARE(names(library.favourites()),
                 (QStringList{u"Alpha"_s, u"Delta"_s, u"Charlie"_s, u"Bravo"_s}));
        QVERIFY(!library.moveUp(a)); // already first

        QVERIFY(library.setPinned(b, true));
        QCOMPARE(library.favourites().first().name, u"Bravo"_s);
        QVERIFY(library.favourites().first().pinned);

        const qint64 morning = library.addFolder(u"Morning"_s);
        const qint64 work = library.addFolder(u"Work"_s);
        QVERIFY(library.setFolder(a, morning));
        QVERIFY(library.setFolder(c, morning));
        QVERIFY(library.setFolder(d, work));
        QCOMPARE(names(library.favourites(morning)), (QStringList{u"Alpha"_s, u"Charlie"_s}));
        // Reordering inside a folder keeps the others where they are in All.
        QVERIFY(library.moveFavourite(c, 0, morning));
        QCOMPARE(names(library.favourites(morning)), (QStringList{u"Charlie"_s, u"Alpha"_s}));
        QCOMPARE(names(library.favourites()),
                 (QStringList{u"Bravo"_s, u"Charlie"_s, u"Delta"_s, u"Alpha"_s}));
        QCOMPARE(library.folders().value(0).stations, 2);
        QCOMPARE(library.folderNamed(u"work"_s), work);
        QVERIFY(library.moveFolder(work, 0));
        QCOMPARE(library.folders().value(0).name, u"Work"_s);
        QVERIFY(library.renameFolder(work, u"Office"_s));
        QVERIFY(library.removeFolder(morning));
        QCOMPARE(library.favouriteCount(), 4); // its stations stay
        QCOMPARE(library.favourites().value(1).folderId, 0);

        QVERIFY(library.sortFavourites(Library::Order::Name));
        QCOMPARE(names(library.favourites()),
                 (QStringList{u"Bravo"_s, u"Alpha"_s, u"Charlie"_s, u"Delta"_s}));
    }

    void removeWithUndo()
    {
        Library library;
        const QString path = newPath();
        QVERIFY(library.open(path));
        const qint64 a = library.addFavourite(station(u"a"_s, u"Alpha"_s));
        library.addFavourite(station(u"b"_s, u"Bravo"_s));
        QVERIFY(library.removeFavourite(a));
        QCOMPARE(names(library.favourites()), QStringList{u"Bravo"_s});
        QVERIFY(library.undoRemove(a));
        QCOMPARE(names(library.favourites()), (QStringList{u"Alpha"_s, u"Bravo"_s}));

        const qint64 own = library.addOwnStation({.name = u"My Stream"_s,
                                                  .url = u"https://own.example/live"_s,
                                                  .picture = {},
                                                  .tags = {},
                                                  .folderId = 0});
        QVERIFY(own);
        QCOMPARE(library.favourites().last().name, u"My Stream"_s);
        QVERIFY(library.station(own)->own);
        QVERIFY(library.removeOwnStation(own));
        QVERIFY(!library.station(own));
        QCOMPARE(library.favouriteCount(), 2);
        QVERIFY(library.undoRemove(own));
        QCOMPARE(library.favouriteCount(), 3);
        // Removed again, and the library reopened: gone for good.
        QVERIFY(library.removeOwnStation(own));
        library.close();
        QVERIFY(library.open(path));
        QVERIFY(!library.undoRemove(own) || !library.station(own));
        QCOMPARE(library.favouriteCount(), 2);
    }

    void editsSurviveTheDirectory()
    {
        Library library;
        QVERIFY(library.open(newPath()));
        auto original = station(u"x"_s, u"Listed Name"_s);
        const qint64 id = library.addFavourite(original);
        QVERIFY(library.editStation(id, Library::Edit{.name = u"My Name"_s,
                                                      .url = {},
                                                      .tags = {},
                                                      .picture = u"/pictures/x.png"_s,
                                                      .homepage = {}}));
        QVERIFY(library.setLoudness(id, 250));
        QCOMPARE(library.station(id)->loudness, Library::kMaxLoudness);
        original.name = u"Renamed Upstream"_s;
        original.codec = u"AAC"_s;
        QCOMPARE(library.remember(original), id);
        const LibraryStation kept = *library.station(id);
        QCOMPARE(kept.name, u"My Name"_s);
        QCOMPARE(kept.codec, u"AAC"_s);
        QCOMPARE(kept.picture, u"/pictures/x.png"_s);
        QVERIFY(!library.editStation(
            id, Library::Edit{.name = u"  "_s, .url = {}, .tags = {}, .picture = {}, .homepage = {}}));
        // A favourite plays on from the copy, whatever the directory does.
        QCOMPARE(kept.toStation().playUrl(), original.url);
    }

    void histories()
    {
        Library library;
        QVERIFY(library.open(newPath()));
        History& history = library.history();
        const qint64 jazz =
            library.remember(station(u"j"_s, u"Jazz Cellar"_s, u"France"_s, u"FR"_s, u"jazz"_s));
        const qint64 news = library.remember(station(u"n"_s, u"Newsline 24"_s, u"United Kingdom"_s, u"GB"_s));
        const QDateTime t0 = QDateTime::currentDateTimeUtc().addSecs(-3600);
        const qint64 e1 = history.startedPlaying(jazz, t0);
        history.stoppedPlaying(e1, t0.addSecs(900));
        const qint64 e2 = history.startedPlaying(news, t0.addSecs(1000));
        Q_UNUSED(e2);
        const QList<StationPlay> plays = history.stations();
        QCOMPARE(plays.size(), 2);
        QCOMPARE(plays[0].station.name, u"Newsline 24"_s);
        QCOMPARE(plays[0].seconds, 0); // still playing
        QCOMPARE(plays[1].seconds, 900);
        QCOMPARE(history.stations(u"france"_s).size(), 1);
        QCOMPARE(history.recentStations(5).value(0).name, u"Newsline 24"_s);

        history.addSong(jazz, u"Jazz Cellar"_s, u"Camille Darcy Trio"_s, u"Blue Hour in Lyon"_s, t0);
        history.addSong(jazz, u"Jazz Cellar"_s, u"Camille Darcy Trio"_s, u"Blue Hour in Lyon"_s,
                        t0.addSecs(30));
        history.addSong(jazz, u"Jazz Cellar"_s, u"Inès Morel"_s, u"Night Tram"_s, t0.addSecs(400));
        history.addSong(news, u"Newsline 24"_s, {}, u"News at ten"_s, t0.addSecs(1200));
        QCOMPARE(history.songCount(), 3); // the repeated title is one play
        QCOMPARE(history.songs().first().title, u"News at ten"_s);
        QCOMPARE(history.songs(u"ines tram"_s).value(0).artist, u"Inès Morel"_s);
        QCOMPARE(history.songCount(u"jazz cellar"_s), 2);
        // One station's songs (Now playing's Show all), with a search among them too.
        QCOMPARE(history.songCount({}, {}, jazz), 2);
        QCOMPARE(history.songCount({}, {}, news), 1);
        QCOMPARE(history.songs({}, {}, 500, 0, jazz).value(0).title, u"Night Tram"_s);
        QCOMPARE(history.songTimes({}, {}, jazz).size(), 2);
        QCOMPARE(history.songCount(u"news"_s, {}, jazz), 0);
        QCOMPARE(history.songCount({}, {}, -1), 0);
        QCOMPARE(history.forgetSongsBefore(t0.addSecs(300)), 1);
        QCOMPARE(history.songCount(), 2);
        // Played stations stay in the library while the history needs them.
        library.tidy();
        QVERIFY(library.station(news));
        QVERIFY(history.clearSongs());
        QVERIFY(history.clearStations());
        library.tidy();
        QVERIFY(!library.station(news));
    }
};

QTEST_GUILESS_MAIN(TestLibraryStore)
#include "tst_library_store.moc"
