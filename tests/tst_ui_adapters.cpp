// The adapters between the services and the interface's model: what the window is shown of the
// station list, the library and the player.

#include "app/adapters/catalogue_adapter.h"
#include "app/adapters/convert.h"
#include "app/adapters/library_adapter.h"
#include "app/adapters/media_link.h"
#include "app/adapters/player_adapter.h"
#include "app/adapters/player_tools_adapter.h"
#include "catalogue_fake_directory.h"
#include "catalogue_test_data.h"
#include "core/db/connection.h"
#include "core/settings/settings.h"
#include "player_fake_station.h"
#include "services/catalogue/catalogue.h"
#include "services/catalogue/catalogue_schema.h"
#include "services/catalogue/catalogue_writer.h"
#include "services/library/history.h"
#include "services/library/library.h"
#include "services/player/player.h"
#include "services/player/recorder.h"
#include "services/player/song_artwork.h"
#include "ui/model/fake_data.h"

#include <QBuffer>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QWidget>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobox;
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
        list[1].codec = u"AAC"_s;
        list[0].bitrate = 192;
        list[0].votes = 10;
        list[2].votes = 50;
        list[4].codec = u"OGG"_s;
        return list;
    }

    /// A catalogue opened on a database filled with stations(), that never reaches the network.
    std::unique_ptr<cat::Catalogue> catalogue(const QString& name, const cat::StationList& more = {})
    {
        const QString path = m_dir.filePath(name);
        {
            core::db::Connection connection;
            if (!cat::schema::open(connection, path)) {
                return nullptr;
            }
            cat::CatalogueWriter writer(connection);
            if (!writer.beginStage() || !writer.stage(stations() + more) ||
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
        // What the places show is read away from the window and comes a moment later.
        QCOMPARE(adapter.stationCount(), 0);
        QTRY_COMPARE(adapter.stationCount(), 5);

        adapter.setHomeCountryCode(u"IN"_s);
        QCOMPARE(adapter.homeCountry(), u"India"_s);
        QTRY_VERIFY(adapter.hasOverview());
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
        // No words and no filter: every station, in the order chosen (owner, 2026-12-20: Show
        // all beside Top voted opened an empty page).
        model::SearchQuery all;
        all.sort = model::Sort::Votes;
        QCOMPARE(adapter.searchCount(all), 5);
        QCOMPARE(adapter.search(all, 10).size(), 5);
        QCOMPARE(adapter.search(all, 1).first().name, u"Bollywood Gold"_s);
        QSignalSpy answered(&adapter, &model::Catalogue::searchAnswered);
        const quint64 ticket = adapter.requestSearch(all, 0, 10, true);
        QTRY_VERIFY(!answered.isEmpty());
        QCOMPARE(answered.first().at(0).toULongLong(), ticket);
        QCOMPARE(answered.first().at(1).toInt(), 5);
        all.sort = model::Sort::Trending;
        QCOMPARE(adapter.search(all, 10).size(), 5);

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
        // One format however the list spells it: AAC finds the stations listed as AAC+ too.
        QCOMPARE(labels.count(u"AAC"_s), 1);
        model::SearchQuery aac;
        aac.format = formats.at(labels.indexOf(u"AAC"_s)).key;
        QCOMPARE(adapter.searchCount(aac), 2);
        QCOMPARE(adapter.topStyles(1).first().name, u"Jazz"_s);

        // The count in the search box is what a search can find: a hidden station is not.
        model::SearchQuery rock;
        rock.text = u"rock"_s;
        adapter.hide(adapter.search(rock, 1).first());
        QTRY_COMPARE(adapter.stationCount(), 4);
        c->stop();
    }

    // An address the list knows is offered under its listed name, not the stream's sentence;
    // its own style stays when it names one.
    void aListedAddressKeepsItsListedName()
    {
        FakeStation stream;
        stream.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 16000);
        stream.setStationName("Drone Zone: Atmospheric ambient space music. Serve Best Chilled.");
        QVERIFY(stream.listen());
        cat::Station listed = station(u"dz"_s, u"SomaFM Drone Zone"_s, u"United States"_s, u"US"_s, u"ambient,drone"_s);
        listed.url = stream.url().toString();
        auto c = catalogue(u"address.sqlite"_s, {listed});
        QVERIFY(c);
        services::library::Library library;
        QVERIFY(library.open(m_dir.filePath(u"address-library.sqlite"_s)));
        app::LibraryAdapter adapter(library, *c);
        QSignalSpy checked(&adapter, &model::Library::addressChecked);
        adapter.checkAddress(stream.url().toString());
        QVERIFY(checked.wait(10000));
        const auto check = checked.first().first().value<model::AddressCheck>();
        QVERIFY(check.plays);
        QCOMPARE(check.name, u"SomaFM Drone Zone"_s);
        QCOMPARE(check.style, u"Ambient, Drone"_s);
        QVERIFY(check.listed.isValid());

        // Added, it is that listed station, under the name the listener gave it.
        const model::StationDetails details{check.address, u"Drone Zone at night"_s, {}, check.style, {}, check.listed.id};
        const model::Station kept = adapter.addStation(details);
        QVERIFY(kept.isValid());
        QVERIFY(!kept.own);
        QCOMPARE(kept.id, check.listed.id);
        QCOMPARE(kept.name, u"Drone Zone at night"_s);
        QCOMPARE(kept.country, u"United States"_s);
        QVERIFY(library.isFavouriteUuid(u"dz"_s));

        // An address the list does not know keeps what the stream calls itself.
        checked.clear();
        adapter.checkAddress(stream.url(u"/other"_s).toString());
        QVERIFY(checked.wait(10000));
        const auto own = checked.first().first().value<model::AddressCheck>();
        QVERIFY(own.plays);
        QVERIFY(own.name.startsWith(u"Drone Zone: Atmospheric"_s));
        QVERIFY(!own.listed.isValid());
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

        // "Play the last station": the station played last starts with the app.
        app::PlayerAdapter starting(player, recorder, *c, favourites, settings);
        starting.restoreLast(true);
        QCOMPARE(starting.state().station.id, jazz.id);
        QVERIFY(starting.state().phase != model::PlayingState::Phase::Stopped);
        // The saved address plays at once, without waiting for the directory.
        QCOMPARE(player.state(), services::Player::State::Connecting);
        QCOMPARE(player.currentUrl(), QUrl(u"https://stream.example/a1"_s));
        starting.stop();
        library.close();
        c->stop();
    }

    // Round 12: Record on a station that names no songs kept nothing, and a recording stopped
    // before a song began from its start kept nothing either, with "Recording 00:40" shown all
    // along. The first is now one file; the second says why nothing was saved.
    void aRecordingKeepsSomethingOrSaysWhy()
    {
        auto c = catalogue(u"keeps.sqlite"_s);
        QVERIFY(c);
        services::library::Library library;
        QVERIFY(library.open(m_dir.filePath(u"keeps-library.sqlite"_s)));
        app::LibraryAdapter favourites(library, *c);
        core::Settings settings(m_dir.filePath(u"keeps.conf"_s));
        settings.setRecordingFolder(m_dir.filePath(u"keeps-recordings"_s));
        services::Player player;
        player.setAudioOutput(u"null"_s);
        if (!player.isAvailable()) {
            QSKIP("libmpv is not available");
        }
        services::Recorder recorder;
        app::PlayerAdapter adapter(player, recorder, *c, favourites, settings);
        QSignalSpy problems(&adapter, &model::Player::problem);
        QSignalSpy saved(&adapter, &model::Player::recordingSaved);
        QSignalSpy keptNothing(&adapter, &model::Player::recordingKeptNothing);
        QSignalSpy finished(&recorder, &services::Recorder::recordingFinished);
        QSignalSpy stopped(&recorder, &services::Recorder::stopped);
        const auto record = [&](FakeStation& station, const QString& id) {
            services::Station played;
            played.id = id;
            played.name = id;
            played.streams.append(services::StationStream{.url = station.url(), .codec = {}, .bitrateKbps = 0});
            player.play(played);
            QTRY_COMPARE_WITH_TIMEOUT(adapter.state().phase, model::PlayingState::Phase::Playing, 15000);
            QTest::qWait(1500);
            adapter.setRecording(true);
            QTRY_VERIFY_WITH_TIMEOUT(adapter.state().recording, 5000);
            QTest::qWait(2500);
            adapter.setRecording(false);
            QTRY_VERIFY_WITH_TIMEOUT(!stopped.isEmpty(), 15000);
            stopped.clear();
            player.stop();
        };

        FakeStation quiet;
        quiet.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 16000);
        QVERIFY(quiet.listen());
        record(quiet, u"no-titles"_s);
        QCOMPARE(finished.count(), 1);
        QVERIFY(finished.at(0).first().value<services::RecordingInfo>().whole);
        QVERIFY(problems.isEmpty());
        // Once the file is written it is said: one whole file, and how long.
        QCOMPARE(saved.count(), 1);
        QCOMPARE(saved.at(0).at(1).toInt(), 1);
        QVERIFY(saved.at(0).at(2).toInt() > 0);
        QVERIFY(adapter.state().savingRecording.isEmpty());

        FakeStation titled;
        titled.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 16000);
        titled.setTitle("StreamTitle='Some Artist - Some Song';");
        QVERIFY(titled.listen());
        record(titled, u"titled"_s);
        QCOMPARE(finished.count(), 1);
        QCOMPARE(keptNothing.count(), 1);
        QCOMPARE(saved.count(), 1);
        QVERIFY(problems.isEmpty());
        library.close();
        c->stop();
    }

    // Found on the real list: Record pressed while the last recording was still being saved did
    // nothing and said nothing, though the button read Record again. It now starts once the
    // last one is saved, and says it waits meanwhile.
    void recordRightAfterStopStartsAgain()
    {
        auto c = catalogue(u"again.sqlite"_s);
        QVERIFY(c);
        services::library::Library library;
        QVERIFY(library.open(m_dir.filePath(u"again-library.sqlite"_s)));
        app::LibraryAdapter favourites(library, *c);
        core::Settings settings(m_dir.filePath(u"again.conf"_s));
        settings.setRecordingFolder(m_dir.filePath(u"again-recordings"_s));
        services::Player player;
        player.setAudioOutput(u"null"_s);
        if (!player.isAvailable()) {
            QSKIP("libmpv is not available");
        }
        services::Recorder recorder;
        app::PlayerAdapter adapter(player, recorder, *c, favourites, settings);
        QSignalSpy saved(&adapter, &model::Player::recordingSaved);
        QSignalSpy finished(&recorder, &services::Recorder::recordingFinished);
        FakeStation sound;
        sound.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 16000);
        QVERIFY(sound.listen());
        services::Station played;
        played.id = u"again"_s;
        played.name = u"Again"_s;
        played.streams.append(services::StationStream{.url = sound.url(), .codec = {}, .bitrateKbps = 0});
        player.play(played);
        QTRY_COMPARE_WITH_TIMEOUT(adapter.state().phase, model::PlayingState::Phase::Playing, 15000);
        QTest::qWait(1000);
        adapter.setRecording(true);
        QTRY_VERIFY_WITH_TIMEOUT(adapter.state().recording, 5000);
        QTest::qWait(2000);
        adapter.setRecording(false);
        QCOMPARE(recorder.state(), services::Recorder::State::Stopping);
        // Pressed again before the first is saved: it waits, and says so.
        adapter.setRecording(true);
        QVERIFY(adapter.state().recording);
        QVERIFY(adapter.state().recordingWaits);
        // The first is saved and told, then the second records.
        QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 1, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(recorder.state(), services::Recorder::State::Recording, 15000);
        QVERIFY(adapter.state().recording);
        QTest::qWait(1500);
        adapter.setRecording(false);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 2, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(saved.count(), 2, 15000);
        // Pressed again and then Stop before the first is saved: nothing more starts.
        adapter.setRecording(true);
        QTRY_COMPARE_WITH_TIMEOUT(recorder.state(), services::Recorder::State::Recording, 15000);
        QTest::qWait(1500);
        adapter.setRecording(false);
        adapter.setRecording(true);
        adapter.setRecording(false);
        QVERIFY(!adapter.state().recording);
        QTRY_COMPARE_WITH_TIMEOUT(recorder.state(), services::Recorder::State::Idle, 15000);
        QTest::qWait(1500);
        QCOMPARE(recorder.state(), services::Recorder::State::Idle);
        QVERIFY(!adapter.state().recording);
        player.stop();
        library.close();
        c->stop();
    }

    // Owner, 2026-12-19: a recording went on after the listener played another station, with no
    // Stop where he looked. Another station now stops and saves it; another quality of the same
    // station and the same station again keep recording.
    void anotherStationStopsTheRecording()
    {
        auto c = catalogue(u"another.sqlite"_s);
        QVERIFY(c);
        services::library::Library library;
        QVERIFY(library.open(m_dir.filePath(u"another-library.sqlite"_s)));
        app::LibraryAdapter favourites(library, *c);
        core::Settings settings(m_dir.filePath(u"another.conf"_s));
        settings.setRecordingFolder(m_dir.filePath(u"another-recordings"_s));
        services::Player player;
        player.setAudioOutput(u"null"_s);
        if (!player.isAvailable()) {
            QSKIP("libmpv is not available");
        }
        services::Recorder recorder;
        app::PlayerAdapter adapter(player, recorder, *c, favourites, settings);
        QSignalSpy finished(&recorder, &services::Recorder::recordingFinished);
        QSignalSpy stopped(&recorder, &services::Recorder::stopped);

        FakeStation sound;
        sound.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 16000);
        QVERIFY(sound.listen());
        const auto station = [&](const QString& id, const QStringList& paths) {
            services::Station s;
            s.id = id;
            s.name = id;
            for (const QString& path : paths) {
                QUrl url = sound.url();
                url.setPath(path);
                s.streams.append(services::StationStream{.url = url, .codec = {}, .bitrateKbps = 0});
            }
            return s;
        };
        const services::Station first = station(u"first"_s, {u"/high"_s, u"/low"_s});
        const auto recordFirst = [&] {
            player.play(first);
            QTRY_COMPARE_WITH_TIMEOUT(adapter.state().phase, model::PlayingState::Phase::Playing, 15000);
            QTest::qWait(1000);
            adapter.setRecording(true);
            QTRY_VERIFY_WITH_TIMEOUT(adapter.state().recording, 5000);
            QTest::qWait(1500);
        };

        // Another quality of the same station, and the same station again: still recording.
        recordFirst();
        player.selectStream(1);
        QTest::qWait(1500);
        QVERIFY(recorder.isActive());
        player.play(first);
        QTest::qWait(1500);
        QVERIFY(recorder.isActive());
        QVERIFY(stopped.isEmpty());

        // Another station: the recording stops, its file is saved, and nothing records out of sight.
        player.play(station(u"second"_s, {u"/other"_s}));
        QTRY_VERIFY_WITH_TIMEOUT(!stopped.isEmpty(), 15000);
        QCOMPARE(finished.count(), 1);
        QVERIFY(QFileInfo::exists(finished.at(0).first().value<services::RecordingInfo>().path));
        QVERIFY(!recorder.isActive());
        QVERIFY(!adapter.state().recording);
        QVERIFY(adapter.state().savingRecording.isEmpty());

        // Stop stops the recording too (owner, 2026-12-19).
        stopped.clear();
        recordFirst();
        adapter.stop();
        QTRY_VERIFY_WITH_TIMEOUT(!stopped.isEmpty(), 15000);
        QVERIFY(!recorder.isActive());

        // The ways the app changes station itself go through the same door: next favourite.
        stopped.clear();
        app::CatalogueAdapter listed(*c);
        model::SearchQuery q;
        q.text = u"jazz cellar"_s;
        favourites.setFavourite(listed.search(q, 1).first(), true);
        recordFirst();
        adapter.playNextFavourite();
        QTRY_VERIFY_WITH_TIMEOUT(!stopped.isEmpty(), 15000);
        QVERIFY(!recorder.isActive());
        player.stop();
        library.close();
        c->stop();
    }

    // One stream reached two ways is one choice in Sound quality, and a choice plays its own
    // stream (a real station listed "MP3 · 128 kbps" twice).
    void soundQualityOffersEachFormatOnce()
    {
        auto c = catalogue(u"formats.sqlite"_s);
        QVERIFY(c);
        services::library::Library library;
        QVERIFY(library.open(m_dir.filePath(u"formats-library.sqlite"_s)));
        app::LibraryAdapter favourites(library, *c);
        core::Settings settings;
        settings.setVisualizer(u"off"_s);
        services::Player player;
        player.setAudioOutput(u"null"_s);
        if (!player.isAvailable()) {
            QSKIP("libmpv is not available");
        }
        services::Recorder recorder;
        app::PlayerAdapter adapter(player, recorder, *c, favourites, settings);
        app::PlayerToolsAdapter tools(player, adapter, *c, favourites, settings);
        FakeStation station;
        station.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 4000);
        QVERIFY(station.listen());
        services::Station played;
        played.id = u"formats"_s;
        played.name = u"Formats FM"_s;
        played.streams = {
            services::StationStream{.url = station.url(u"/mp3"_s), .codec = u"MP3"_s, .bitrateKbps = 128},
            services::StationStream{.url = station.url(u"/mp3-again"_s), .codec = u"MP3"_s, .bitrateKbps = 128},
            services::StationStream{.url = station.url(u"/small"_s), .codec = u"AAC"_s, .bitrateKbps = 64},
        };
        player.play(played);
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), services::Player::State::Playing, 15000);
        const QList<model::StreamChoice> choices = tools.facts().streams;
        QCOMPARE(choices.size(), 2);
        QVERIFY(choices.at(0).current);
        QCOMPARE(choices.at(1).label, u"AAC · 64 kbps"_s);
        tools.chooseStream(1);
        QTRY_COMPARE_WITH_TIMEOUT(player.streamIndex(), 2, 15000);
        player.stop();
        library.close();
        c->stop();
    }

    void aLookChosenMidPlayAppears()
    {
        auto c = catalogue(u"looks.sqlite"_s);
        QVERIFY(c);
        services::library::Library library;
        QVERIFY(library.open(m_dir.filePath(u"looks-library.sqlite"_s)));
        app::LibraryAdapter favourites(library, *c);
        core::Settings settings;
        settings.setVisualizer(u"off"_s);
        services::Player player;
        player.setAudioOutput(u"null"_s);
        if (!player.isAvailable()) {
            QSKIP("libmpv is not available");
        }
        services::Recorder recorder;
        app::PlayerAdapter adapter(player, recorder, *c, favourites, settings);
        app::PlayerToolsAdapter tools(player, adapter, *c, favourites, settings);
        FakeStation station;
        station.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 4000);
        QVERIFY(station.listen());
        services::Station played;
        played.id = u"looks"_s;
        played.name = u"Looks FM"_s;
        played.streams.append(services::StationStream{.url = station.url(), .codec = {}, .bitrateKbps = 0});
        player.play(played);
        // Before its first sound a station listed without its format still names its stream
        // (an audit found a ticked blank row in Sound quality).
        for (const model::StreamChoice& choice : tools.facts().streams) {
            QVERIFY(!choice.label.isEmpty());
        }
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), services::Player::State::Playing, 15000);
        QSignalSpy states(&player, &services::Player::stateChanged);
        // Off when the station started; a look chosen now shows at once, the sound untouched.
        tools.setVisualizerRunning(true);
        QSignalSpy levels(&tools, &model::PlayerTools::levelsChanged);
        tools.setVisualizerMode(model::VisualizerMode::Bars);
        QVERIFY(levels.wait(2000));
        QCOMPARE(player.state(), services::Player::State::Playing);
        QCOMPARE(states.count(), 0);
        QCOMPARE(station.connections(), 1);
        tools.setVisualizerRunning(false);
        player.stop();
        library.close();
        c->stop();
    }

    void wakesOnlyWhatPlayed()
    {
        using Step = app::PlayerAdapter::WakeStep;
        using State = services::Player::State;
        QCOMPARE(app::PlayerAdapter::wakeStep(State::Playing, false), Step::Reconnect);
        QCOMPARE(app::PlayerAdapter::wakeStep(State::Reconnecting, true), Step::Reconnect);
        QCOMPARE(app::PlayerAdapter::wakeStep(State::NotAnswering, true), Step::Retry);
        QCOMPARE(app::PlayerAdapter::wakeStep(State::NotAnswering, false), Step::Nothing);
        QCOMPARE(app::PlayerAdapter::wakeStep(State::Stopped, true), Step::Nothing);
        QCOMPARE(app::PlayerAdapter::wakeStep(State::Idle, false), Step::Nothing);
        QCOMPARE(app::PlayerAdapter::wakeStep(State::Connecting, true), Step::Nothing);
    }

    void coversOnlyWhenAllowed()
    {
        QImage image(4, 4, QImage::Format_RGB32);
        image.fill(Qt::red);
        QByteArray png;
        QBuffer buffer(&png);
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QVERIFY(image.save(&buffer, "PNG"));
        const QByteArray found = QJsonDocument(QJsonObject{
            {u"recordings"_s,
             QJsonArray{QJsonObject{
                 {u"score"_s, 100},
                 {u"releases"_s, QJsonArray{QJsonObject{
                                     {u"id"_s, u"r1"_s},
                                     {u"status"_s, u"Official"_s},
                                     {u"release-group"_s, QJsonObject{{u"id"_s, u"g1"_s},
                                                                     {u"primary-type"_s, u"Album"_s},
                                                                     {u"secondary-types"_s, QJsonArray()}}}}}}}}}})
                                    .toJson();
        testdata::FakeDirectory server([&](const testdata::FakeRequest& request) {
            if (request.path == u"/ws/2/recording") {
                return testdata::FakeReply{.status = 200, .body = found, .delayMs = 0, .cutShort = false,
                                           .neverAnswer = false};
            }
            if (request.path.startsWith(u"/release-group/g1/front")) {
                return testdata::FakeReply{.status = 200, .body = png, .delayMs = 0, .cutShort = false,
                                           .neverAnswer = false};
            }
            return testdata::FakeReply{.status = 404, .body = {}, .delayMs = 0, .cutShort = false,
                                       .neverAnswer = false};
        });
        auto c = catalogue(u"covers.sqlite"_s);
        QVERIFY(c);
        services::library::Library library;
        QVERIFY(library.open(m_dir.filePath(u"covers-library.sqlite"_s)));
        app::LibraryAdapter favourites(library, *c);
        core::Settings settings(m_dir.filePath(u"covers.conf"_s));
        services::Player player;
        player.setAudioOutput(u"null"_s);
        services::Recorder recorder;
        app::PlayerAdapter adapter(player, recorder, *c, favourites, settings);
        services::SongArtwork artwork;
        artwork.setUserAgent("Radiobox/test ( test@example.invalid )");
        artwork.setServers(server.url(), server.url());
        artwork.setCacheFolder(m_dir.filePath(u"covers"_s));
        adapter.setArtwork(&artwork);

        // Off: nothing is sent.
        settings.setSongCovers(false);
        Q_EMIT player.songChanged(services::SongInfo{.artist = u"Shreya Nair"_s, .title = u"Saawan Aaya"_s, .raw = {}});
        QTest::qWait(200);
        QVERIFY(server.requests().isEmpty());
        QVERIFY(adapter.state().song.coverFile.isEmpty());

        // On: the cover is fetched, kept as a file, and shown with the song.
        settings.setSongCovers(true);
        Q_EMIT player.songChanged(services::SongInfo{.artist = u"Shreya Nair"_s, .title = u"Saawan Aaya"_s, .raw = {}});
        QTRY_VERIFY_WITH_TIMEOUT(!adapter.state().song.coverFile.isEmpty(), 5000);
        QVERIFY(QFile::exists(adapter.state().song.coverFile));

        // A title alone is not looked up; a later song does not keep the earlier cover.
        const qsizetype asked = server.requests().size();
        Q_EMIT player.songChanged(services::SongInfo{.artist = {}, .title = u"News at nine"_s, .raw = {}});
        QTest::qWait(200);
        QCOMPARE(server.requests().size(), asked);
        QVERIFY(adapter.state().song.coverFile.isEmpty());
        library.close();
        c->stop();
    }

    void mediaControlsFollowThePlayer()
    {
        model::FakeData data;
        QWidget window;
        platform::MediaControls controls(
            {.name = u"radiobox-test"_s, .displayName = u"Radiobox"_s, .desktopEntry = u"com.ktechpit.radiobox"_s});
        app::MediaLink link(controls, *data.player(), *data.library(), window);

        const model::PlayingState first = data.player()->state();
        QCOMPARE(controls.nowPlaying().station, first.station.name);
        QCOMPARE(controls.nowPlaying().title, first.song.title);
        QCOMPARE(controls.status(), app::MediaLink::statusOf(first));
        QVERIFY(controls.canGoNext());

        Q_EMIT controls.stopRequested();
        QVERIFY(!data.player()->state().isActive());
        QCOMPARE(controls.status(), platform::MediaControls::Status::Stopped);
        Q_EMIT controls.playRequested();
        QVERIFY(data.player()->state().isActive());
        QCOMPARE(controls.status(), platform::MediaControls::Status::Playing);
        Q_EMIT controls.playPauseRequested();
        QVERIFY(!data.player()->state().isActive());

        Q_EMIT controls.volumeRequested(0.35);
        QCOMPARE(data.player()->state().volume, 35);
        QCOMPARE(controls.volume(), 0.35);

        const QString before = data.player()->state().station.id;
        Q_EMIT controls.nextRequested();
        QVERIFY(data.player()->state().station.id != before);

        Q_EMIT controls.raiseRequested();
        QVERIFY(window.isVisible());

        model::PlayingState covered = data.player()->state();
        covered.song.coverFile = u"/covers/a.jpg"_s;
        QCOMPARE(app::MediaLink::nowPlayingOf(covered).artUrl, QUrl::fromLocalFile(u"/covers/a.jpg"_s));
        QVERIFY(app::MediaLink::nowPlayingOf(model::PlayingState{}).station.isEmpty());
    }
};

QTEST_MAIN(TestUiAdapters)
#include "tst_ui_adapters.moc"
