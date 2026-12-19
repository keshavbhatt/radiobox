// The adapters between the services and the interface's model: what the window is shown of the
// station list, the library and the player.

#include "app/adapters/catalogue_adapter.h"
#include "app/adapters/convert.h"
#include "app/adapters/library_adapter.h"
#include "app/adapters/player_adapter.h"
#include "catalogue_test_data.h"
#include "core/db/connection.h"
#include "core/settings/settings.h"
#include "services/catalogue/catalogue.h"
#include "services/catalogue/catalogue_schema.h"
#include "services/catalogue/catalogue_writer.h"
#include "services/library/history.h"
#include "services/library/library.h"
#include "services/player/player.h"
#include "services/player/recorder.h"

#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobird;
using testdata::station;

namespace cat = services::catalogue;
namespace model = ui::model;

class TestUiAdapters : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    static cat::StationList stations()
    {
        cat::StationList list{
            station(u"a1"_s, u"Jazz Cellar"_s, u"France"_s, u"FR"_s, u"jazz,swing,bebop"_s, 900),
            station(u"a2"_s, u"Bebop Lounge"_s, u"The United States Of America"_s, u"US"_s, u"jazz"_s, 500),
            station(u"a3"_s, u"Bollywood Gold"_s, u"India"_s, u"IN"_s, u"bollywood,hindi"_s, 800),
            station(u"a4"_s, u"Desi Dhun"_s, u"India"_s, u"IN"_s, u"hindi pop"_s, 300),
            station(u"a5"_s, u"Rock Depot"_s, u"Canada"_s, u"CA"_s, u"rock"_s, 100),
        };
        list[0].codec = u"AAC+"_s;
        list[0].bitrate = 192;
        list[0].votes = 10;
        list[2].votes = 50;
        list[4].codec = u"OGG"_s;
        return list;
    }

    /// A catalogue opened on a database filled with stations(), that never reaches the network.
    std::unique_ptr<cat::Catalogue> catalogue(const QString& name)
    {
        const QString path = m_dir.filePath(name);
        {
            core::db::Connection connection;
            if (!cat::schema::open(connection, path)) {
                return nullptr;
            }
            cat::CatalogueWriter writer(connection);
            if (!writer.beginStage() || !writer.stage(stations()) ||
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

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(m_dir.isValid());
    }

    void convertsStations()
    {
        cat::Station s = station(u"x"_s, u"  Swing Street "_s, u"The United Kingdom Of Great Britain"_s, u"GB"_s,
                                 u"swing,jazz,big band"_s);
        s.codec = u"AAC+"_s;
        s.notAnswering = true;
        const model::Station m = app::convert::toModel(s);
        QCOMPARE(m.id, u"x"_s);
        QCOMPARE(m.name, u"Swing Street"_s);
        QCOMPARE(m.country, u"United Kingdom"_s);
        QCOMPARE(m.styles, u"Swing, Jazz"_s);
        QCOMPARE(m.codec, u"AAC"_s);
        QVERIFY(!m.answering);
        QCOMPARE(m.address, s.url);

        QCOMPARE(app::convert::codecName(u"OPUS"_s), u"Opus"_s);
        QCOMPARE(app::convert::codecName(u"unknown"_s), QString());
        QCOMPARE(app::convert::countryName(u"ZZ"_s, u"Atlantis"_s), u"Atlantis"_s);
        QCOMPARE(app::convert::countryCode(u"India"_s), u"IN"_s);
        QCOMPARE(app::convert::ownId(42), u"lib:42"_s);
        QCOMPARE(app::convert::libraryIdOf(u"lib:42"_s), 42);
        QCOMPARE(app::convert::libraryIdOf(u"a1"_s), 0);
    }

    void mapsQueries()
    {
        model::SearchQuery q;
        q.text = u" jazz "_s;
        q.country = u"FR"_s;
        q.format = u"AAC"_s;
        q.minBitrate = 192;
        cat::StationQuery out = app::CatalogueAdapter::toQuery(q, 20, 40);
        QCOMPARE(out.text, u"jazz"_s);
        QCOMPARE(out.countryCode, u"FR"_s);
        QCOMPARE(out.codec, u"AAC"_s);
        QCOMPARE(out.minBitrate, 192);
        QCOMPARE(out.limit, 20);
        QCOMPARE(out.offset, 40);
        // Words typed: the best matches first; nothing typed: the most played.
        QCOMPARE(out.sort, cat::Sort::Relevance);
        q.text.clear();
        QCOMPARE(app::CatalogueAdapter::toQuery(q, 1, 0).sort, cat::Sort::Popular);
        q.sort = model::Sort::Name;
        QCOMPARE(app::CatalogueAdapter::toQuery(q, 1, 0).sort, cat::Sort::Name);
    }

    void answersFromTheCatalogue()
    {
        auto c = catalogue(u"catalogue.sqlite"_s);
        QVERIFY(c);
        app::CatalogueAdapter adapter(*c);
        QCOMPARE(adapter.stationCount(), 5);

        adapter.setHomeCountryCode(u"IN"_s);
        QCOMPARE(adapter.homeCountry(), u"India"_s);
        const model::Stations popular = adapter.popularIn(adapter.homeCountry(), 10);
        QCOMPARE(popular.size(), 2);
        QCOMPARE(popular.first().name, u"Bollywood Gold"_s);
        QCOMPARE(adapter.topVoted(1).first().name, u"Bollywood Gold"_s);

        model::SearchQuery q;
        q.text = u"jazz"_s;
        QCOMPARE(adapter.searchCount(q), 2);
        const model::Stations found = adapter.search(q, 10);
        QCOMPARE(found.size(), 2);
        QCOMPARE(found.first().name, u"Jazz Cellar"_s);
        QCOMPARE(found.first().format(), u"AAC \u00b7 192 kbps"_s);
        q.minBitrate = 192;
        QCOMPARE(adapter.searchCount(q), 1);
        QVERIFY(adapter.search(model::SearchQuery{}, 10).isEmpty());

        const QList<model::Choice> countries = adapter.choices(model::ChoiceKind::Country);
        QCOMPARE(countries.first().label, u"India"_s);
        QCOMPARE(countries.first().count, 2);
        QCOMPARE(adapter.choiceCount(model::ChoiceKind::Country), 4);
        const QList<model::Choice> formats = adapter.choices(model::ChoiceKind::Format);
        QStringList labels;
        for (const model::Choice& f : formats) {
            labels << f.label;
        }
        QVERIFY(labels.contains(u"AAC"_s));
        QVERIFY(labels.contains(u"Vorbis"_s));
        QCOMPARE(adapter.topStyles(1).first().name, u"Jazz"_s);
        c->stop();
    }

    void keepsFavouritesAndHistory()
    {
        auto c = catalogue(u"favourites.sqlite"_s);
        QVERIFY(c);
        services::library::Library library;
        QVERIFY(library.open(m_dir.filePath(u"library.sqlite"_s)));
        app::LibraryAdapter adapter(library, *c);
        QSignalSpy changed(&adapter, &model::Library::favouritesChanged);

        app::CatalogueAdapter listed(*c);
        model::SearchQuery q;
        q.text = u"rock"_s;
        const model::Station rock = listed.search(q, 1).first();
        QVERIFY(!adapter.isFavourite(rock.id));
        adapter.setFavourite(rock, true);
        QVERIFY(adapter.isFavourite(rock.id));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(adapter.favourites().size(), 1);
        QCOMPARE(adapter.favourites().first().id, rock.id);
        QCOMPARE(adapter.favourites().first().country, u"Canada"_s);

        // An own station is known by its library id.
        const qint64 own = library.addOwnStation({.name = u"Mine"_s, .url = u"https://mine.example/live"_s,
                                                  .picture = {}, .tags = {}, .folderId = 0});
        QVERIFY(adapter.isFavourite(app::convert::ownId(own)));
        QCOMPARE(adapter.favourites().last().name, u"Mine"_s);
        QVERIFY(adapter.favourites().last().own);

        adapter.setFavourite(rock, false);
        QVERIFY(!adapter.isFavourite(rock.id));

        QSignalSpy history(&adapter, &model::Library::historyChanged);
        const qint64 id = adapter.remember(rock);
        QVERIFY(id != 0);
        const qint64 entry = library.history().startedPlaying(id);
        library.history().stoppedPlaying(entry);
        QVERIFY(history.count() > 0);
        QCOMPARE(adapter.recentlyPlayed(5).first().id, rock.id);
        library.close();
        c->stop();
    }

    void playsThroughTheAdapter()
    {
        auto c = catalogue(u"player.sqlite"_s);
        QVERIFY(c);
        services::library::Library library;
        QVERIFY(library.open(m_dir.filePath(u"player-library.sqlite"_s)));
        app::LibraryAdapter favourites(library, *c);
        core::Settings settings;
        services::Player player;
        player.setAudioOutput(u"null"_s);
        services::Recorder recorder;
        app::PlayerAdapter adapter(player, recorder, *c, favourites, settings);
        QCOMPARE(adapter.state().phase, model::PlayingState::Phase::Nothing);

        app::CatalogueAdapter listed(*c);
        model::SearchQuery q;
        q.text = u"jazz cellar"_s;
        const model::Station jazz = listed.search(q, 1).first();
        const services::Station playable = adapter.playable(jazz, QUrl(u"https://fresh.example/jazz"_s));
        QCOMPARE(playable.id, jazz.id);
        QVERIFY(playable.streams.size() >= 2);
        QCOMPARE(playable.streams.first().url, QUrl(u"https://fresh.example/jazz"_s));
        QCOMPARE(playable.streams.at(1).url, QUrl(u"https://stream.example/a1"_s));

        // The last station played is ready to play again at the start.
        const qint64 id = favourites.remember(jazz);
        library.history().stoppedPlaying(library.history().startedPlaying(id));
        adapter.restoreLast();
        QCOMPARE(adapter.state().phase, model::PlayingState::Phase::Stopped);
        QCOMPARE(adapter.state().station.id, jazz.id);

        QSignalSpy state(&adapter, &model::Player::stateChanged);
        adapter.setVolume(35);
        QCOMPARE(adapter.state().volume, 35);
        QCOMPARE(settings.volume(), 35);
        adapter.setMuted(true);
        QVERIFY(adapter.state().muted);
        adapter.setVolume(40);
        QVERIFY(!adapter.state().muted);
        QVERIFY(state.count() >= 3);

        // Next favourite with none kept plays nothing.
        adapter.playNextFavourite();
        QCOMPARE(adapter.state().phase, model::PlayingState::Phase::Stopped);
        library.close();
        c->stop();
    }
};

QTEST_GUILESS_MAIN(TestUiAdapters)
#include "tst_ui_adapters.moc"
