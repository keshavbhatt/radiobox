#include "services/catalogue/catalogue.h"
#include "services/catalogue/seed_file.h"

#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobird::services::catalogue;

// The bundled station list: its format, and the first start with the real one when it is there
// (scripts/fetch-stations.py makes it).
class TestCatalogueSeed : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    QString writeSeed(const QByteArray& plain)
    {
        const QString path = m_dir.filePath(u"tiny.seed"_s);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            return {};
        }
        file.write(qCompress(plain, 9));
        return path;
    }

private Q_SLOTS:
    void readsTheFormat()
    {
        const QString path =
            writeSeed("#radiobird-seed\t1\t1766000000\t3\n"
                      "stationuuid\tname\turl\tcodec\tbitrate\tclickcount\tgeo_lat\tgeo_long\ttags\n"
                      "u1\tJazz Cellar\thttps://a.example/live\tAAC\t192\t50\t48.8\t2.3\tjazz,bebop\n"
                      "u2\tNo Address\t\tMP3\t128\t5\t\t\t\n"
                      "u3\tRaag Sagar\thttps://b.example/live\tFLAC\t900\t1\t\t\tclassical\n");
        seed::Info info;
        StationList all;
        QVERIFY(seed::read(
            path, 1,
            [&all](const StationList& batch) {
                all += batch;
                return true;
            },
            &info));
        QCOMPARE(info.fetchedAt, 1766000000);
        QCOMPARE(info.stations, 3);
        QCOMPARE(all.size(), 2); // a station without an address is left out
        QCOMPARE(all[0].name, u"Jazz Cellar"_s);
        QCOMPARE(all[0].bitrate, 192);
        QVERIFY(all[0].hasGeo);
        QCOMPARE(all[0].tags, u"jazz,bebop"_s);
        QVERIFY(!all[1].hasGeo);
        QCOMPARE(all[1].codec, u"FLAC"_s);
    }

    void refusesOtherFiles()
    {
        QVERIFY(!seed::read(writeSeed("#radiobird-seed\t99\t0\t0\n"), 10,
                            [](const StationList&) { return true; }));
        QVERIFY(!seed::read(m_dir.filePath(u"missing.seed"_s), 10, [](const StationList&) { return true; }));
    }

    void firstStartWithTheRealList()
    {
        const QString seedPath = QString::fromUtf8(RADIOBIRD_SEED_PATH);
        if (!QFileInfo::exists(seedPath)) {
            QSKIP("no bundled station list: run scripts/fetch-stations.py");
        }
        const QString db = m_dir.filePath(u"first-start.sqlite"_s);
        Catalogue catalogue;
        catalogue.setAutoRefresh(false);
        QSignalSpy ready(&catalogue, &Catalogue::ready);
        QSignalSpy changed(&catalogue, &Catalogue::stationsChanged);
        QElapsedTimer timer;
        timer.start();
        catalogue.start(db, seedPath);
        QVERIFY(ready.wait(10000));
        const qint64 readyMs = timer.elapsed();
        QVERIFY(changed.wait(10000));
        const qint64 firstMs = timer.elapsed();
        StationQuery shelf;
        shelf.limit = 12;
        QCOMPARE(catalogue.reader().search(shelf).size(), 12);
        QVERIFY(changed.wait(60000));
        const qint64 seededMs = timer.elapsed();
        const int stations = catalogue.reader().stationCount();
        QVERIFY(stations > 30000);

        // A few typed searches on the real list, each keystroke timed.
        const QStringList typed{u"jazz"_s, u"bbc radio"_s, u"radio paradise"_s,
                                u"lofi"_s, u"bollywood"_s, u"deutschlandfunk"_s,
                                u"cafe"_s};
        qint64 worst = 0;
        qint64 total = 0;
        int keystrokes = 0;
        for (const QString& query : typed) {
            for (qsizetype n = 1; n <= query.size(); ++n) {
                StationQuery q;
                q.text = query.left(n);
                timer.restart();
                const StationList found = catalogue.reader().search(q);
                Q_UNUSED(catalogue.reader().count(q));
                const qint64 ms = timer.elapsed();
                if (ms > 30) {
                    qInfo().noquote() << u"slow keystroke:"_s << q.text << ms << u"ms"_s;
                }
                worst = std::max(worst, ms);
                total += ms;
                ++keystrokes;
                QVERIFY(!found.isEmpty());
            }
        }
        StationQuery popular;
        popular.countryCode = u"IN"_s;
        timer.restart();
        const StationList inIndia = catalogue.reader().search(popular);
        const qint64 popularMs = timer.elapsed();
        timer.restart();
        const auto countries =
            catalogue.reader().facets(radiobird::services::catalogue::schema::FacetKind::Country);
        const auto tags =
            catalogue.reader().facets(radiobird::services::catalogue::schema::FacetKind::Tag, 50);
        const qint64 facetMs = timer.elapsed();
        StationQuery jazz;
        jazz.text = u"jazz"_s;
        QStringList top;
        for (const Station& s : catalogue.reader().search(jazz).mid(0, 8)) {
            top << s.name;
        }
        qInfo().noquote() << u"seed: %1 bytes; database after the first start: %2 bytes; %3 stations shown"_s
                                 .arg(QFileInfo(seedPath).size())
                                 .arg(QFileInfo(db).size() + QFileInfo(db + u"-wal"_s).size())
                                 .arg(stations);
        qInfo().noquote() << u"first start: database open in %1 ms, the most played stations in %2 ms, every "
                             "station searchable after %3 ms"_s.arg(readyMs)
                                 .arg(firstMs)
                                 .arg(seededMs);
        qInfo().noquote()
            << u"real list, per keystroke (50 results and the count): %1 ms on average, %2 ms at "
               "worst; popular in India %3 ms; all countries and top 50 tags %4 ms"_s
                   .arg(static_cast<double>(total) / keystrokes, 0, 'f', 1)
                   .arg(worst)
                   .arg(popularMs)
                   .arg(facetMs);
        qInfo().noquote() << u"\"jazz\" gives:"_s << top.join(u", ");
        qInfo().noquote() << countries.size() << u"countries,"_s << tags.size() << u"tags; first tags:"_s
                          << tags.value(0).key << tags.value(1).key << tags.value(2).key;
        QVERIFY(!inIndia.isEmpty());
        QCOMPARE(inIndia.first().countryCode, u"IN"_s);
        // RADIOBIRD_TEST_KEEP=<file> keeps a copy of the database, to look inside it.
        if (const QString keep = qEnvironmentVariable("RADIOBIRD_TEST_KEEP"); !keep.isEmpty()) {
            catalogue.stop();
            QFile::remove(keep);
            QVERIFY(QFile::copy(db, keep));
        }
    }
};

QTEST_GUILESS_MAIN(TestCatalogueSeed)
#include "tst_catalogue_seed.moc"
