// The styles and languages the filters, Home's "By style" and Browse's style tiles offer: made
// from the stations' tags with places, noise and rare tags left out and spellings made one.

#include "app/adapters/catalogue_adapter.h"
#include "app/adapters/choice_lists.h"
#include "app/adapters/convert.h"
#include "catalogue_test_data.h"
#include "core/db/connection.h"
#include "services/catalogue/catalogue.h"
#include "services/catalogue/catalogue_reader.h"
#include "services/catalogue/catalogue_schema.h"
#include "services/catalogue/catalogue_writer.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobird;
using testdata::station;

namespace cat = services::catalogue;
namespace lists = app::choice_lists;
namespace model = ui::model;

namespace {

// Tags of the real list that are places, languages or words about the station, not styles.
const QStringList kNotStyles{u"usa"_s,
                             u"united states"_s,
                             u"south america"_s,
                             u"western europe"_s,
                             u"mexico"_s,
                             u"brazil"_s,
                             u"germany"_s,
                             u"california"_s,
                             u"new york"_s,
                             u"ny"_s,
                             u"tx"_s,
                             u"london"_s,
                             u"music"_s,
                             u"radio"_s,
                             u"fm"_s,
                             u"local"_s,
                             u"entretenimiento"_s,
                             u"english"_s,
                             u"spanish"_s,
                             u"public radio"_s,
                             u"community radio"_s,
                             u"norteamerica"_s,
                             u"latinoamerica"_s,
                             u"india"_s,
                             u"central america"_s,
                             u"africa"_s,
                             u"de"_s,
                             u"br"_s,
                             u"estacion"_s,
                             u"moi merino"_s,
                             u"venezuela"_s,
                             u"canadian"_s};

cat::Facet facet(const QString& key, int count)
{
    return cat::Facet{.key = key, .label = key, .count = count};
}

QStringList keysOf(const QList<lists::Group>& groups)
{
    QStringList out;
    for (const lists::Group& g : groups) {
        out << g.key;
    }
    return out;
}

} // namespace

class TestChoiceLists : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    std::unique_ptr<cat::Catalogue> catalogue(const cat::StationList& stations)
    {
        const QString path = m_dir.filePath(u"catalogue.sqlite"_s);
        {
            core::db::Connection connection;
            if (!cat::schema::open(connection, path)) {
                return nullptr;
            }
            cat::CatalogueWriter writer(connection);
            if (!writer.beginStage() || !writer.stage(stations) ||
                !writer.commitStage(u"test"_s, QDateTime::currentDateTimeUtc())) {
                return nullptr;
            }
        }
        auto c = std::make_unique<cat::Catalogue>();
        c->directory()->setServers({QUrl(u"http://127.0.0.1:9"_s)});
        c->setAutoRefresh(false);
        c->setSearchOnline(false);
        c->setReportPlays(false);
        QSignalSpy ready(c.get(), &cat::Catalogue::ready);
        c->start(path, m_dir.filePath(u"no.seed"_s));
        if (!c->isReady() && !ready.wait(10000)) {
            return nullptr;
        }
        return c;
    }

    static void checkClean(const QList<lists::Group>& styles)
    {
        QVERIFY(!styles.isEmpty());
        QVERIFY(styles.size() <= lists::kMostStyles);
        for (const lists::Group& style : styles) {
            QVERIFY2(!kNotStyles.contains(style.key), qPrintable(style.key));
        }
        for (qsizetype i = 1; i < styles.size(); ++i) {
            QVERIFY(styles.at(i - 1).count >= styles.at(i).count);
        }
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(m_dir.isValid());
    }

    void stylesLeaveOutPlacesAndNoise()
    {
        QList<cat::Facet> tags;
        for (const QString& key : kNotStyles) {
            tags << facet(key, 3000);
        }
        tags << facet(u"pop"_s, 5000) << facet(u"pop music"_s, 700) << facet(u"musica pop"_s, 300)
             << facet(u"hip hop"_s, 400) << facet(u"hiphop"_s, 250) << facet(u"rnb"_s, 300)
             << facet(u"noticias"_s, 400) << facet(u"news"_s, 2800) << facet(u"80s"_s, 1000)
             << facet(u"1980s"_s, 140) << facet(u"101 5"_s, 90) << facet(u"rare"_s, 3);
        const QList<cat::Facet> countries{
            cat::Facet{.key = u"US"_s, .label = u"The United States Of America"_s, .count = 9},
            cat::Facet{.key = u"IN"_s, .label = u"India"_s, .count = 9}};
        const QList<cat::Facet> spoken{facet(u"english"_s, 17000), facet(u"spanish"_s, 7000)};
        const QSet<QString> places = lists::placeNames(countries, {u"california"_s, u"new york"_s});
        const QList<lists::Group> styles = lists::styles(tags, spoken, places);
        checkClean(styles);
        QCOMPARE(keysOf(styles), (QStringList{u"pop"_s, u"news"_s, u"80s"_s, u"hip hop"_s, u"rnb"_s}));
        QCOMPARE(styles.at(0).count, 6000);
        QCOMPARE(styles.at(0).label, u"Pop"_s);
        QCOMPARE(styles.at(3).count, 650);
        QCOMPARE(styles.at(3).keys.size(), 2);
        QCOMPARE(styles.at(4).label, u"R&B"_s);
    }

    void stylesAreCapped()
    {
        QList<cat::Facet> tags;
        for (int i = 0; i < 12000; ++i) {
            tags << facet(u"style %1"_s.arg(QChar(u'a' + (i % 26))) + QString(i / 26 + 1, u'x'), 12000 - i);
        }
        const QList<lists::Group> styles = lists::styles(tags, {}, {});
        QCOMPARE(styles.size(), lists::kMostStyles);
        QCOMPARE(styles.first().count, 12000);
    }

    void languagesMakeSpellingsOne()
    {
        const QList<cat::Facet> spoken{facet(u"english"_s, 17000),
                                       facet(u"spanish"_s, 7000),
                                       facet(u"espanol"_s, 61),
                                       facet(u"castellano espanol"_s, 131),
                                       facet(u"deutsch"_s, 40),
                                       facet(u"german"_s, 5000),
                                       facet(u"british english"_s, 164),
                                       facet(u"ingles espanol"_s, 8),
                                       facet(u"romania"_s, 136),
                                       facet(u"spain"_s, 11),
                                       facet(u"rock"_s, 4),
                                       facet(u"haitian creole"_s, 20),
                                       facet(u"ar"_s, 19)};
        const QSet<QString> places = lists::placeNames({}, {});
        const QList<lists::Group> languages = lists::languages(spoken, places);
        QCOMPARE(keysOf(languages),
                 (QStringList{u"english"_s, u"spanish"_s, u"german"_s, u"haitian creole"_s}));
        QCOMPARE(languages.at(1).count, 7192);
        QCOMPARE(languages.at(0).count, 17164);
    }

    void aFormatIsNamedByItsSound()
    {
        QCOMPARE(app::convert::codecName(u"UNKNOWN,H.264"_s), QString());
        QCOMPARE(app::convert::codecName(u"AAC+,H.264"_s), u"AAC"_s);
        QCOMPARE(app::convert::codecName(u"MP3"_s), u"MP3"_s);
    }

    void theAdapterOffersTheCleanedStyles()
    {
        cat::StationList stations{
            station(u"a1"_s, u"One"_s, u"France"_s, u"FR"_s, u"hip hop,france,music"_s, 900),
            station(u"a2"_s, u"Two"_s, u"France"_s, u"FR"_s, u"hiphop,western europe"_s, 800),
            station(u"a3"_s, u"Three"_s, u"India"_s, u"IN"_s, u"Hip-Hop,radio"_s, 700),
            station(u"a4"_s, u"Four"_s, u"India"_s, u"IN"_s, u"jazz,india,fm"_s, 600),
            station(u"a5"_s, u"Five"_s, u"Canada"_s, u"CA"_s, u"jazz music,usa"_s, 500),
            station(u"a6"_s, u"Six"_s, u"Canada"_s, u"CA"_s, u"rock,south america"_s, 400),
        };
        auto c = catalogue(stations);
        QVERIFY(c);
        app::CatalogueAdapter adapter(*c);
        QTRY_VERIFY(adapter.hasOverview());

        const QList<model::Choice> styles = adapter.choices(model::ChoiceKind::Style);
        QStringList labels;
        for (const model::Choice& s : styles) {
            labels << s.label;
        }
        QCOMPARE(labels, (QStringList{u"Hip hop"_s, u"Jazz"_s, u"Rock"_s}));
        QCOMPARE(styles.first().count, 3);

        // Home's "By style" and Browse's tiles are the same list, in the same order.
        QStringList tiles;
        for (const model::Style& s : adapter.topStyles(3)) {
            tiles << s.name;
        }
        QCOMPARE(tiles, labels);

        // A style found by its key, as the filter names it, or by its name, as a tile does,
        // finds the stations of all its spellings.
        model::SearchQuery byKey;
        byKey.style = styles.first().key;
        QCOMPARE(adapter.searchCount(byKey), 3);
        model::SearchQuery byName;
        byName.style = u"Hip hop"_s.toLower();
        QCOMPARE(adapter.search(byName, 10).size(), 3);
        model::SearchQuery jazz;
        jazz.style = u"jazz"_s;
        QCOMPARE(adapter.searchCount(jazz), 2);
        c->stop();
    }

    /// The real list, when a copy of it is named: RADIOBIRD_REAL_CATALOGUE=<catalogue.sqlite>.
    void theRealListIsClean()
    {
        const QString file = qEnvironmentVariable("RADIOBIRD_REAL_CATALOGUE");
        if (file.isEmpty()) {
            QSKIP("RADIOBIRD_REAL_CATALOGUE not set");
        }
        core::db::Connection connection;
        QVERIFY(connection.open(file));
        const cat::CatalogueReader reader(connection);
        QElapsedTimer clock;
        clock.start();
        const QList<cat::Facet> spoken = reader.facets(cat::schema::FacetKind::Language, -1);
        const QSet<QString> places =
            lists::placeNames(reader.facets(cat::schema::FacetKind::Country, -1), reader.stateNames());
        const QList<lists::Group> styles =
            lists::styles(reader.facets(cat::schema::FacetKind::Tag, -1), spoken, places);
        checkClean(styles);
        const QList<lists::Group> languages = lists::languages(spoken, places);
        qInfo("made in %lld ms", clock.elapsed());
        QStringList shown;
        for (const lists::Group& s : styles) {
            shown << u"%1 %2"_s.arg(s.label).arg(s.count);
        }
        qInfo("%lld styles: %s", static_cast<long long>(styles.size()), qPrintable(shown.join(u", "_s)));
        shown.clear();
        for (const lists::Group& l : languages) {
            shown << u"%1 %2"_s.arg(l.label).arg(l.count);
        }
        qInfo("%lld languages: %s", static_cast<long long>(languages.size()),
              qPrintable(shown.join(u", "_s)));
    }
};

QTEST_MAIN(TestChoiceLists)
#include "tst_choice_lists.moc"
