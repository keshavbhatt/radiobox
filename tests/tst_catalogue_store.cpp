#include "catalogue_test_data.h"
#include "core/db/connection.h"
#include "core/db/search_text.h"
#include "services/catalogue/catalogue_reader.h"
#include "services/catalogue/catalogue_schema.h"
#include "services/catalogue/catalogue_writer.h"
#include "services/catalogue/logo_fallback.h"

#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <memory>

using namespace Qt::StringLiterals;
using namespace radiobox::services::catalogue;
namespace text = radiobox::core::db::text;
using radiobox::core::db::Connection;
using testdata::station;

class TestCatalogueStore : public QObject
{
    Q_OBJECT

private:
    struct Store
    {
        std::unique_ptr<Connection> connection = std::make_unique<Connection>();
        std::unique_ptr<CatalogueWriter> writer;
        std::unique_ptr<CatalogueReader> reader;
    };

    Store open(const QString& name)
    {
        Store s;
        if (!schema::open(*s.connection, m_dir.filePath(name))) {
            return s;
        }
        s.writer = std::make_unique<CatalogueWriter>(*s.connection);
        s.reader = std::make_unique<CatalogueReader>(*s.connection);
        return s;
    }

    static bool fill(CatalogueWriter& writer, const StationList& list)
    {
        if (!writer.beginStage()) {
            return false;
        }
        for (qsizetype i = 0; i < list.size(); i += 2000) {
            if (!writer.stage(list.mid(i, 2000))) {
                return false;
            }
        }
        return writer.commitStage(u"test"_s, QDateTime::currentDateTimeUtc());
    }

    static QStringList names(const StationList& list)
    {
        QStringList result;
        for (const Station& s : list) {
            result << s.name;
        }
        return result;
    }

    // A small list with the cases the ranking and merging tests look at.
    static StationList small()
    {
        StationList list{
            station(u"a"_s, u"Jazz"_s, u"France"_s, u"FR"_s, u"jazz"_s, 10),
            station(u"b"_s, u"Radio Swiss Jazz"_s, u"Switzerland"_s, u"CH"_s, u"jazz,smooth jazz"_s, 9000),
            station(u"c"_s, u"Jazz Cellar"_s, u"France"_s, u"FR"_s, u"jazz,bebop"_s, 50),
            station(u"d"_s, u"Bebop Lounge"_s, u"The United States Of America"_s, u"US"_s, u"jazz"_s, 800),
            station(u"e"_s, u"Café del Mar"_s, u"Spain"_s, u"ES"_s, u"chillout"_s, 300),
            station(u"f"_s, u"Radio Zindagi"_s, u"India"_s, u"IN"_s, u"hindi"_s, 20),
            station(u"g"_s, u"Nordlys FM"_s, u"Norway"_s, u"NO"_s, u"pop"_s, 40),
            // The same station listed twice in one country, and once more elsewhere with its stream.
            station(u"h1"_s, u"Rock Depot"_s, u"Canada"_s, u"CA"_s, u"rock"_s, 100),
            station(u"h2"_s, u"ROCK-DEPOT"_s, u"Canada"_s, u"CA"_s, u"rock"_s, 500),
            station(u"h3"_s, u"Rock Depot"_s, u"Germany"_s, u"DE"_s, u"rock"_s, 5),
        };
        list[9].url = list[7].url; // h3: same name, same stream, another country
        list[1].codec = u"AAC"_s;
        list[1].bitrate = 256;
        list[1].language = u"german,french"_s;
        return list;
    }

    QTemporaryDir m_dir;

private Q_SLOTS:
    void textFolding()
    {
        QCOMPARE(text::fold(u"Café Ñandú"), u"cafe nandu"_s);
        QCOMPARE(text::key(u"  Radio-Paradise!! 2 "), u"radio paradise 2"_s);
        QCOMPARE(text::words(u"Él día"), (QStringList{u"el"_s, u"dia"_s}));
        const auto ranges = text::matches(u"Late Night Jazz, jazzy", u"JAZ");
        QCOMPARE(ranges.size(), 2);
        QCOMPARE(ranges[0], (text::Range{.start = 11, .length = 3}));
        QCOMPARE(ranges[1], (text::Range{.start = 17, .length = 3}));
        QCOMPARE(text::matches(u"Café del Mar", u"cafe").value(0), (text::Range{.start = 0, .length = 4}));
        QVERIFY(text::matches(u"Nojazz", u"jazz").isEmpty());
        QCOMPARE(text::editDistance(u"zindgi", u"zindagi", 2), 1);
        QCOMPARE(text::editDistance(u"abc", u"xyzw", 2), 3);
        // Two neighbours swapped are one slip, not two.
        QCOMPARE(text::editDistance(u"radoi", u"radio", 1), 1);
        QCOMPARE(text::editDistance(u"kxep", u"kexp", 1), 1);
        QCOMPARE(text::editDistance(u"ab", u"ba", 2), 1);
        QCOMPARE(text::gluedParts(u"radio1"_s), (QStringList{u"radio"_s, u"1"_s}));
        QCOMPARE(text::gluedParts(u"jazz"_s), QStringList{u"jazz"_s});
    }

    void logoTiles()
    {
        QCOMPARE(radiobox::services::catalogue::logoFallback(u"Radio Zindagi Lucknow").initials, u"ZL"_s);
        QCOMPARE(radiobox::services::catalogue::logoFallback(u"Jazz Cellar").initials, u"JC"_s);
        QCOMPARE(radiobox::services::catalogue::logoFallback(u"Radio FM").initials, u"RF"_s);
        QCOMPARE(radiobox::services::catalogue::logoFallback(u"!!!").initials, QString());
        QCOMPARE(radiobox::services::catalogue::logoFallback(u"jazz cellar").hue,
                 radiobox::services::catalogue::logoFallback(u"Jazz Cellar").hue);
        const int hue = radiobox::services::catalogue::logoFallback(u"Nordlys FM").hue;
        QVERIFY(hue >= 0 && hue < 360);
    }

    void rankingAndFilters()
    {
        Store s = open(u"small.sqlite"_s);
        QVERIFY(s.reader);
        QVERIFY(fill(*s.writer, small()));
        StationQuery q;
        q.text = u"jazz"_s;
        const QStringList found = names(s.reader->search(q));
        // The exact name, then names that start with it, then the rest by match and plays.
        QCOMPARE(found.value(0), u"Jazz"_s);
        QCOMPARE(found.value(1), u"Jazz Cellar"_s);
        QCOMPARE(found.size(), 4);
        QVERIFY(found.indexOf(u"Radio Swiss Jazz"_s) < found.indexOf(u"Bebop Lounge"_s));

        q.text = u"cafe"_s;
        QCOMPARE(names(s.reader->search(q)), QStringList{u"Café del Mar"_s});
        q.text = u"zin"_s;
        QCOMPARE(names(s.reader->search(q)), QStringList{u"Radio Zindagi"_s});
        q.text = u"india"_s; // the country is searched too
        QCOMPARE(names(s.reader->search(q)), QStringList{u"Radio Zindagi"_s});

        q.text = u"jazz"_s;
        q.countryCode = u"fr"_s;
        QCOMPARE(s.reader->count(q), 2);
        q.countryCode.clear();
        q.codec = u"aac"_s;
        q.minBitrate = 192;
        QCOMPARE(names(s.reader->search(q)), QStringList{u"Radio Swiss Jazz"_s});
        q = {};
        q.language = u"French"_s;
        QCOMPARE(names(s.reader->search(q)), QStringList{u"Radio Swiss Jazz"_s});
        q = {};
        q.tag = u"bebop"_s;
        QCOMPARE(names(s.reader->search(q)), QStringList{u"Jazz Cellar"_s});
        q = {};
        q.sort = Sort::Name;
        q.limit = 3;
        QCOMPARE(names(s.reader->search(q)), (QStringList{u"Bebop Lounge"_s, u"Café del Mar"_s, u"Jazz"_s}));
        q.offset = 3;
        QCOMPARE(names(s.reader->search(q)).value(0), u"Jazz Cellar"_s);

        const QList<Facet> tags = s.reader->facets(schema::FacetKind::Tag, 1);
        QCOMPARE(tags.value(0).key, u"jazz"_s);
        QCOMPARE(tags.value(0).count, 4);
        const QList<Facet> countries = s.reader->facets(schema::FacetKind::Country);
        QCOMPARE(countries.value(0).key, u"FR"_s);
        QCOMPARE(countries.value(0).label, u"France"_s);
        QCOMPARE(countries.value(0).count, 2);
    }

    void duplicatesAreOneStation()
    {
        Store s = open(u"dupes.sqlite"_s);
        QVERIFY(fill(*s.writer, small()));
        StationQuery q;
        q.text = u"rock depot"_s;
        const StationList shown = s.reader->search(q);
        QCOMPARE(shown.size(), 1);
        QCOMPARE(shown[0].uuid, u"h2"_s); // the most played listing is shown
        QCOMPARE(shown[0].otherStreams, 2);
        const StationList streams = s.reader->alternatives(u"h3"_s);
        QCOMPARE(streams.size(), 3);
        QCOMPARE(streams[0].uuid, u"h2"_s);
        q.onePerStation = false;
        QCOMPARE(s.reader->count(q), 3);
        QCOMPARE(s.reader->stationCount(), 8);
    }

    void deadStations()
    {
        Store s = open(u"dead.sqlite"_s);
        QVERIFY(fill(*s.writer, small()));
        const QDateTime day1 = QDateTime::currentDateTimeUtc();
        StationQuery q;
        q.text = u"nordlys"_s;
        s.writer->recordFailure(u"g"_s, day1);
        QVERIFY(!s.reader->search(q).value(0).notAnswering);
        s.writer->recordFailure(u"g"_s, day1);
        QVERIFY(s.reader->search(q).value(0).notAnswering);
        QVERIFY(s.reader->station(u"g"_s)->notAnswering);
        // Failures on three different days hide it where dead stations are hidden.
        s.writer->recordFailure(u"g"_s, day1.addDays(1));
        QCOMPARE(s.reader->count(q), 1);
        s.writer->recordFailure(u"g"_s, day1.addDays(2));
        QCOMPARE(s.reader->count(q), 0);
        q.hideDead = false;
        QCOMPARE(s.reader->count(q), 1);
        // One good play clears it.
        s.writer->recordSuccess(u"g"_s);
        q.hideDead = true;
        QCOMPARE(s.reader->count(q), 1);
        QVERIFY(!s.reader->search(q).value(0).notAnswering);
        // Old failures are forgotten.
        s.writer->recordFailure(u"g"_s, day1.addDays(-60));
        s.writer->recordFailure(u"g"_s, day1.addDays(-59));
        QVERIFY(!s.reader->search(q).value(0).notAnswering);
        s.writer->recordFailure(u"g"_s, day1);
        QVERIFY(!s.reader->search(q).value(0).notAnswering);
    }

    void hiddenStations()
    {
        Store s = open(u"hidden.sqlite"_s);
        QVERIFY(fill(*s.writer, small()));
        QVERIFY(s.writer->setHidden(u"e"_s, u"Café del Mar"_s, true, QDateTime::currentDateTimeUtc()));
        StationQuery q;
        q.text = u"cafe"_s;
        QCOMPARE(s.reader->count(q), 0);
        QCOMPARE(s.reader->hidden().value(0).name, u"Café del Mar"_s);
        QVERIFY(s.writer->setHidden(u"e"_s, {}, false, QDateTime::currentDateTimeUtc()));
        QCOMPARE(s.reader->count(q), 1);
    }

    // Add a station finds the listed station at an address, written another way too.
    void stationAtAnAddress()
    {
        Store s = open(u"address.sqlite"_s);
        QVERIFY(fill(*s.writer, small()));
        const Station listed = small().at(1);
        QString written = listed.url;
        written.replace(u"https://"_s, u"HTTP://www."_s);
        const auto found = s.reader->stationAt(written + u'/');
        QVERIFY(found.has_value());
        QCOMPARE(found->uuid, listed.uuid);
        QVERIFY(!s.reader->stationAt(u"https://nowhere.example/live"_s).has_value());
        QVERIFY(!s.reader->stationAt(u"  "_s).has_value());
    }

    void liveResultsMerge()
    {
        Store s = open(u"merge.sqlite"_s);
        QVERIFY(fill(*s.writer, small()));
        Station changed = small().at(2);
        const QString rankedFirst = [&s] {
            StationQuery all;
            all.sort = Sort::Popular;
            return s.reader->search(all).value(0).uuid;
        }();
        changed.name = u"Jazz Cellar Paris"_s;
        changed.urlResolved = u"https://new.example/cellar"_s;
        // Another server of the directory counts it differently: the list's ranking stays
        // (an audit saw search results reorder a moment after they were shown).
        QVERIFY(changed.uuid != rankedFirst);
        changed.votes = changed.votes + 100000;
        changed.clickCount = changed.clickCount + 100000;
        const StationList live{
            changed,
            station(u"new1"_s, u"Blue Note Lisboa"_s, u"Portugal"_s, u"PT"_s, u"jazz"_s, 70),
            // Already known under another listing: merged into it, not new.
            station(u"new2"_s, u"Jazz"_s, u"France"_s, u"FR"_s, u"jazz"_s, 1),
        };
        const CatalogueWriter::MergeResult result = s.writer->merge(live);
        QVERIFY(result.ok);
        QCOMPARE(result.added, QStringList{u"new1"_s});
        QCOMPARE(result.updated, 1);
        StationQuery q;
        q.text = u"lisboa"_s;
        QCOMPARE(names(s.reader->search(q)), QStringList{u"Blue Note Lisboa"_s});
        q.text = u"paris"_s;
        QCOMPARE(s.reader->search(q).value(0).playUrl(), u"https://new.example/cellar"_s);
        QCOMPARE(s.reader->search(q).value(0).votes, small().at(2).votes);
        {
            StationQuery all;
            all.sort = Sort::Popular;
            QCOMPARE(s.reader->search(all).value(0).uuid, rankedFirst);
        }
        q.text = u"jazz"_s;
        q.countryCode = u"FR"_s;
        QCOMPARE(s.reader->count(q), 2);
        QCOMPARE(s.reader->alternatives(u"new2"_s).size(), 2);
        // Facets follow.
        const QList<Facet> countries = s.reader->facets(schema::FacetKind::Country);
        QVERIFY(std::any_of(countries.cbegin(), countries.cend(),
                            [](const Facet& f) { return f.key == u"PT"_s; }));
    }

    void suggestions()
    {
        Store s = open(u"suggest.sqlite"_s);
        QVERIFY(fill(*s.writer, small()));
        StationQuery q;
        q.text = u"radio zindgi lucknow"_s;
        QCOMPARE(s.reader->count(q), 0);
        const QStringList offered = s.reader->suggestions(q.text);
        QVERIFY2(offered.contains(u"radio zindagi"_s), qPrintable(offered.join(u" | ")));
        // Letters typed at random are no typo of anything: nothing is offered.
        q.text = u"zzqqx"_s;
        QCOMPARE(s.reader->suggestions(q.text), QStringList());
        q.text = u"rqqqx"_s;
        QCOMPARE(s.reader->suggestions(q.text), QStringList());
        // Two letters swapped: the word with the same letters, not one a letter off.
        q.text = u"radoi zindagi"_s;
        QCOMPARE(s.reader->suggestions(q.text).value(0), u"radio zindagi"_s);
        q.text = u"rock dipot"_s;
        QCOMPARE(s.reader->suggestions(q.text).value(0), u"rock depot"_s);
    }

    void gluedWordsFindTheirParts()
    {
        Store s = open(u"glued.sqlite"_s);
        StationList list = small();
        list << station(u"r1"_s, u"BBC Radio 1"_s, u"United Kingdom"_s, u"GB"_s, u"pop"_s, 900)
             << station(u"r2"_s, u"BCC Gospel"_s, u"Nigeria"_s, u"NG"_s, u"gospel"_s, 3);
        QVERIFY(fill(*s.writer, list));
        StationQuery q;
        q.text = u"bbc radio1"_s;
        QCOMPARE(names(s.reader->search(q)), QStringList{u"BBC Radio 1"_s});
        // "bcc" finds a station alone, but not with the other words: it is the typo.
        q.text = u"bcc radio 1"_s;
        QCOMPARE(s.reader->count(q), 0);
        QCOMPARE(s.reader->suggestions(q.text).value(0), u"bbc radio 1"_s);
    }

    void replaceKeepsLocalMarks()
    {
        Store s = open(u"replace.sqlite"_s);
        QVERIFY(fill(*s.writer, small()));
        s.writer->recordFailure(u"g"_s, QDateTime::currentDateTimeUtc());
        s.writer->recordFailure(u"g"_s, QDateTime::currentDateTimeUtc());
        StationList next = small();
        next.removeAt(4); // Café del Mar left the directory
        next.append(station(u"z"_s, u"Zeta Radio"_s));
        QVERIFY(fill(*s.writer, next));
        StationQuery q;
        q.text = u"cafe"_s;
        QCOMPARE(s.reader->count(q), 0);
        q.text = u"zeta"_s;
        QCOMPARE(s.reader->count(q), 1);
        QVERIFY(s.reader->station(u"g"_s)->notAnswering);
        // A list that fails halfway leaves the one in place.
        QVERIFY(s.writer->beginStage());
        QVERIFY(s.writer->stage({station(u"only"_s, u"Only One"_s)}));
        s.writer->abortStage();
        QCOMPARE(s.reader->stationCount(), 8);
    }

    void searchSpeedAtFullSize_data()
    {
        QTest::addColumn<bool>("fullText");
        QTest::newRow("full-text index") << true;
        QTest::newRow("fallback without FTS5") << false;
    }

    void searchSpeedAtFullSize()
    {
        QFETCH(bool, fullText);
        if (!fullText) {
            qputenv("RADIOBOX_CATALOGUE_NO_FTS", "1");
        }
        Store s = open(fullText ? u"big.sqlite"_s : u"big-nofts.sqlite"_s);
        qunsetenv("RADIOBOX_CATALOGUE_NO_FTS");
        QVERIFY(s.reader);
        QCOMPARE(s.reader->hasFullText(), fullText);
        const StationList list = testdata::generated(70000);
        QElapsedTimer timer;
        timer.start();
        QVERIFY(fill(*s.writer, list));
        const qint64 fillMs = timer.elapsed();

        // Every keystroke of a few searches, as typed: the results and their count.
        const QStringList typed{u"jazz lounge"_s, u"cafe"_s, u"radio paradise 12"_s, u"sunrise b"_s,
                                u"india"_s};
        qint64 worst = 0;
        qint64 total = 0;
        int keystrokes = 0;
        for (const QString& query : typed) {
            for (qsizetype n = 1; n <= query.size(); ++n) {
                StationQuery q;
                q.text = query.left(n);
                timer.restart();
                const StationList found = s.reader->search(q);
                const int count = s.reader->count(q);
                const qint64 ms = timer.elapsed();
                QVERIFY(count >= found.size());
                worst = std::max(worst, ms);
                total += ms;
                ++keystrokes;
            }
        }
        qInfo().noquote()
            << u"70,000 stations (%1): filled in %2 ms; per keystroke (50 results and the count) "
               "%3 ms on average, %4 ms at worst"_s.arg(fullText ? u"FTS5"_s : u"fallback"_s)
                   .arg(fillMs)
                   .arg(static_cast<double>(total) / keystrokes, 0, 'f', 1)
                   .arg(worst);
        if (fullText) {
            QVERIFY2(worst < 100, "a keystroke took 100 ms or more");
        }
        StationQuery q;
        q.text = u"jazz lounge"_s;
        const StationList found = s.reader->search(q);
        QVERIFY(!found.isEmpty());
        QVERIFY(text::key(found[0].name).startsWith(u"jazz lounge"_s));
    }
};

QTEST_GUILESS_MAIN(TestCatalogueStore)
#include "tst_catalogue_store.moc"
