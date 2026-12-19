#include "catalogue_fake_directory.h"
#include "catalogue_test_data.h"
#include "services/catalogue/catalogue.h"
#include "services/catalogue/catalogue_reader.h"
#include "services/catalogue/directory_client.h"
#include "services/catalogue/radio_browser_json.h"

#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobox::services::catalogue;
using testdata::FakeDirectory;
using testdata::FakeReply;
using testdata::FakeRequest;

namespace {

QJsonObject json(const QString& uuid, const QString& name, const QString& url, int clicks = 10)
{
    return QJsonObject{{u"stationuuid"_s, uuid},
                       {u"name"_s, name},
                       {u"url"_s, url},
                       {u"url_resolved"_s, url},
                       {u"countrycode"_s, u"DE"_s},
                       {u"country"_s, u"Germany"_s},
                       {u"tags"_s, u"jazz,blues"_s},
                       {u"codec"_s, u"MP3"_s},
                       {u"bitrate"_s, 128},
                       {u"clickcount"_s, clicks},
                       {u"votes"_s, 3},
                       {u"lastcheckok"_s, 1}};
}

QByteArray list(int count, const QString& prefix = u"Station"_s)
{
    QJsonArray array;
    for (int i = 0; i < count; ++i) {
        array.append(json(u"uuid-%1"_s.arg(i), u"%1 %2"_s.arg(prefix).arg(i),
                          u"https://s%1.example/live"_s.arg(i), count - i));
    }
    return QJsonDocument(array).toJson(QJsonDocument::Compact);
}

FakeReply ok(const QByteArray& body)
{
    FakeReply r;
    r.body = body;
    return r;
}

FakeReply status(int code)
{
    FakeReply r;
    r.status = code;
    return r;
}

FakeReply silence()
{
    FakeReply r;
    r.neverAnswer = true;
    return r;
}

FakeReply later(const QByteArray& body, int ms)
{
    FakeReply r = ok(body);
    r.delayMs = ms;
    return r;
}

FakeReply cutShort(const QByteArray& body)
{
    FakeReply r = ok(body);
    r.cutShort = true;
    return r;
}

StationQuery text(const QString& words)
{
    StationQuery q;
    q.text = words;
    return q;
}

} // namespace

class TestCatalogueDirectory : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    int m_files = 0;

    // A catalogue on an empty list (no bundled one), talking to the given servers only.
    std::unique_ptr<Catalogue> catalogue(const QList<QUrl>& servers)
    {
        auto c = std::make_unique<Catalogue>();
        c->directory()->setServers(servers);
        c->directory()->setTimeout(3000);
        c->setAutoRefresh(false);
        QSignalSpy ready(c.get(), &Catalogue::ready);
        c->start(m_dir.filePath(u"catalogue-%1.sqlite"_s.arg(++m_files)), m_dir.filePath(u"no.seed"_s));
        if (!ready.wait(10000)) {
            return nullptr;
        }
        return c;
    }

private Q_SLOTS:
    void failsOverToTheNextServer()
    {
        FakeDirectory broken([](const FakeRequest&) { return status(503); });
        FakeDirectory good([](const FakeRequest& r) {
            if (r.path == u"/json/stations/search"_s) {
                return ok(list(3, r.query.queryItemValue(u"name"_s)));
            }
            return status(404);
        });
        DirectoryClient client;
        client.setUserAgent("Radiobox/9.9");
        client.setServers({FakeDirectory::deadUrl(), broken.url(), good.url()});
        QSignalSpy received(&client, &DirectoryClient::stationsReceived);
        QSignalSpy reach(&client, &DirectoryClient::reachChanged);
        StationQuery query;
        query.text = u"jazz"_s;
        query.countryCode = u"DE"_s;
        query.minBitrate = 128;
        query.sort = Sort::Votes;
        const DirectoryClient::Id id = client.search(query, 25);
        QVERIFY(received.wait(10000));
        QCOMPARE(received.first().at(0).value<DirectoryClient::Id>(), id);
        const auto stations = received.first().at(1).value<StationList>();
        QCOMPARE(stations.size(), 3);
        QCOMPARE(stations.first().name, u"jazz 0"_s);
        QCOMPARE(client.reach(), DirectoryClient::Reach::Online);
        QCOMPARE(broken.requests().size(), 1);
        const FakeRequest& asked = good.requests().first();
        QCOMPARE(asked.userAgent, QByteArray("Radiobox/9.9"));
        // Nothing about the listener: not the system's languages, which Qt sends by itself.
        QCOMPARE(asked.acceptLanguage, QByteArray("en"));
        QCOMPARE(asked.query.queryItemValue(u"countrycode"_s), u"DE"_s);
        QCOMPARE(asked.query.queryItemValue(u"bitrateMin"_s), u"128"_s);
        QCOMPARE(asked.query.queryItemValue(u"order"_s), u"votes"_s);
        QCOMPARE(asked.query.queryItemValue(u"limit"_s), u"25"_s);
        QCOMPARE(asked.query.queryItemValue(u"hidebroken"_s), u"true"_s);
    }

    void slowServerTimesOut()
    {
        FakeDirectory silent([](const FakeRequest&) { return silence(); });
        FakeDirectory good([](const FakeRequest&) { return ok(list(1)); });
        DirectoryClient client;
        client.setTimeout(500);
        client.setServers({silent.url(), good.url()});
        QSignalSpy received(&client, &DirectoryClient::stationsReceived);
        client.stationsByUuid({u"uuid-0"_s});
        QVERIFY(received.wait(10000));
        QCOMPARE(good.requests().first().path, u"/json/stations/byuuid"_s);
        QCOMPARE(good.requests().first().query.queryItemValue(u"uuids"_s), u"uuid-0"_s);
    }

    void offlineIsAStateNotAnError()
    {
        DirectoryClient client;
        client.setTimeout(500);
        client.setServers({FakeDirectory::deadUrl(), FakeDirectory::deadUrl()});
        QSignalSpy failed(&client, &DirectoryClient::failed);
        QSignalSpy reach(&client, &DirectoryClient::reachChanged);
        client.search(text(u"x"_s));
        QVERIFY(failed.wait(10000));
        QCOMPARE(client.reach(), DirectoryClient::Reach::Offline);
        QCOMPARE(reach.size(), 1);
    }

    // A hotel's or a station's sign-in page answers 200 with HTML in place of the directory: it
    // is no answer, so the next server is asked, and with none left the search failed (it did
    // not find "no stations"); the daily update keeps the saved list.
    void aSignInPageIsNoAnswer()
    {
        const auto portal = [](const FakeRequest&) {
            return ok("<!DOCTYPE html><html><body>Sign in to the hotel's network</body></html>");
        };
        FakeDirectory signIn(portal);
        FakeDirectory good([](const FakeRequest&) { return ok(list(2)); });
        DirectoryClient client;
        client.setServers({signIn.url(), good.url()});
        QSignalSpy received(&client, &DirectoryClient::stationsReceived);
        QSignalSpy failed(&client, &DirectoryClient::failed);
        client.search(text(u"jazz"_s));
        QVERIFY(received.wait(10000));
        QCOMPARE(received.first().at(1).value<StationList>().size(), 2);

        client.setServers({signIn.url()});
        received.clear();
        client.search(text(u"jazz"_s));
        QVERIFY(failed.wait(10000));
        QVERIFY(received.isEmpty());

        int served = 0;
        FakeDirectory server([&served, portal](const FakeRequest& r) {
            return ++served == 1 ? ok(list(300)) : portal(r);
        });
        auto c = catalogue({server.url()});
        QVERIFY(c);
        QSignalSpy finished(c.get(), &Catalogue::refreshFinished);
        c->refreshNow();
        QVERIFY(finished.wait(30000));
        QCOMPARE(c->reader().stationCount(), 300);
        c->refreshNow();
        QVERIFY(finished.wait(30000));
        QVERIFY(!finished.last().at(0).toBool());
        QCOMPARE(c->reader().stationCount(), 300);
    }

    void clickAndVote()
    {
        FakeDirectory server([](const FakeRequest& r) {
            if (r.path.startsWith(u"/json/url/"_s)) {
                return ok("{\"ok\":\"true\",\"message\":\"retrieved station url\",\"stationuuid\":\"u1\","
                          "\"name\":\"One\",\"url\":\"https://fresh.example/stream\"}");
            }
            if (r.path.startsWith(u"/json/vote/"_s)) {
                return ok("{\"ok\":false,\"message\":\"you are voting for the same station too often\"}");
            }
            return status(404);
        });
        DirectoryClient client;
        client.setServers({server.url()});
        QSignalSpy clicked(&client, &DirectoryClient::clickReported);
        QSignalSpy voted(&client, &DirectoryClient::voted);
        client.reportClick(u"u1"_s);
        client.vote(u"u1"_s);
        QVERIFY(clicked.wait(5000));
        QCOMPARE(clicked.first().at(2).toUrl(), QUrl(u"https://fresh.example/stream"_s));
        QVERIFY(voted.size() == 1 || voted.wait(5000));
        QCOMPARE(voted.first().at(2).toBool(), false);
        // Answered, and refused: "too often".
        QCOMPARE(voted.first().at(3).toBool(), true);
        QCOMPARE(server.requests().first().path, u"/json/url/u1"_s);
    }

    void cancelledRequestsSayNothing()
    {
        FakeDirectory slow([](const FakeRequest&) { return later(list(1), 300); });
        DirectoryClient client;
        client.setServers({slow.url()});
        QSignalSpy received(&client, &DirectoryClient::stationsReceived);
        QSignalSpy failed(&client, &DirectoryClient::failed);
        const DirectoryClient::Id first = client.search(text(u"a"_s));
        client.cancel(first);
        const DirectoryClient::Id second = client.search(text(u"ab"_s));
        QVERIFY(received.wait(5000));
        QTest::qWait(400);
        QCOMPARE(received.size(), 1);
        QCOMPARE(received.first().at(0).value<DirectoryClient::Id>(), second);
        QCOMPARE(failed.size(), 0);
    }

    void liveSearchMergesNewStations()
    {
        FakeDirectory server(
            [](const FakeRequest& r) { return ok(list(3, r.query.queryItemValue(u"name"_s))); });
        auto c = catalogue({server.url()});
        QVERIFY(c);
        QSignalSpy started(c.get(), &Catalogue::liveSearchStarted);
        QSignalSpy finished(c.get(), &Catalogue::liveSearchFinished);
        // Typing: only the text after the pause goes out.
        for (const QString& typed : {u"z"_s, u"zo"_s, u"zou"_s, u"zouk"_s}) {
            c->searchLive(text(typed));
            QTest::qWait(50);
        }
        QVERIFY(finished.wait(5000));
        QCOMPARE(server.requests().size(), 1);
        QCOMPARE(server.requests().first().query.queryItemValue(u"name"_s), u"zouk"_s);
        QCOMPARE(started.size(), 1);
        QCOMPARE(finished.first().at(0).toString(), u"zouk"_s);
        QCOMPARE(finished.first().at(1).toStringList().size(), 3); // "3 new stations"
        const StationList found = c->reader().search(text(u"zouk"_s));
        QCOMPARE(found.size(), 3);
        // The same search again adds nothing new.
        c->searchLive(text(u"zouk"_s));
        QVERIFY(finished.wait(5000));
        QCOMPARE(finished.last().at(1).toStringList().size(), 0);
    }

    void liveSearchOfflineTellsOnce()
    {
        auto c = catalogue({FakeDirectory::deadUrl()});
        QVERIFY(c);
        QSignalSpy unavailable(c.get(), &Catalogue::liveSearchUnavailable);
        c->searchLive(text(u"rock"_s));
        QVERIFY(unavailable.wait(5000));
        c->searchLive(text(u"rocks"_s));
        QTest::qWait(1500);
        QCOMPARE(unavailable.size(), 1);
        QCOMPARE(c->reach(), DirectoryClient::Reach::Offline);
        c->setSearchOnline(false);
        c->searchLive(text(u"pop"_s));
        QTest::qWait(600);
        QCOMPARE(unavailable.size(), 1);
    }

    void resolveBeforePlay()
    {
        int asked = 0;
        FakeDirectory server([&asked](const FakeRequest& r) {
            if (r.path.startsWith(u"/json/url/"_s) || r.path == u"/json/stations/byuuid"_s) {
                ++asked;
            }
            if (r.path == u"/json/url/uuid-7"_s) {
                QJsonObject o{{u"ok"_s, true}, {u"url"_s, u"https://moved.example/live"_s}};
                return ok(QJsonDocument(o).toJson());
            }
            return silence();
        });
        auto c = catalogue({server.url()});
        QVERIFY(c);
        QSignalSpy address(c.get(), &Catalogue::playAddress);
        // Counting plays off: nothing is asked; the saved address (none here) plays.
        c->setReportPlays(false);
        c->resolveForPlay(u"uuid-7"_s);
        QVERIFY(address.wait(5000));
        QVERIFY(!address.first().at(2).toBool());
        QTest::qWait(300);
        QCOMPARE(asked, 0);
        // Counting on: the click is reported and its answer gives the station's address.
        c->setReportPlays(true);
        c->resolveForPlay(u"uuid-7"_s);
        QVERIFY(address.wait(Catalogue::kResolveWaitMs + 3000));
        QCOMPARE(asked, 1);
    }

    void refreshReplacesTheListAtOnce()
    {
        int served = 0;
        FakeDirectory server([&served](const FakeRequest& r) {
            if (r.path != u"/json/stations"_s) {
                return status(404);
            }
            ++served;
            // First a full list, then one that breaks off halfway, then one far too short.
            if (served == 1) {
                return ok(list(5000));
            }
            if (served == 2) {
                return cutShort(list(6000, u"Other"_s));
            }
            return ok(list(10));
        });
        auto c = catalogue({server.url()});
        QVERIFY(c);
        QSignalSpy finished(c.get(), &Catalogue::refreshFinished);
        QSignalSpy progress(c.get(), &Catalogue::refreshProgress);
        QElapsedTimer timer;
        timer.start();
        c->refreshNow();
        QVERIFY(c->isRefreshing());
        QVERIFY(finished.wait(30000));
        qInfo("refresh of 5000 stations from the local server: %lld ms",
              static_cast<long long>(timer.elapsed()));
        QVERIFY(finished.first().at(0).toBool());
        QVERIFY(!progress.isEmpty());
        QCOMPARE(c->reader().stationCount(), 5000);
        QVERIFY(c->refreshedAt().isValid());
        QCOMPARE(server.requests().first().query.queryItemValue(u"hidebroken"_s), u"true"_s);

        c->refreshNow();
        QVERIFY(finished.wait(30000));
        QVERIFY(!finished.last().at(0).toBool());
        QCOMPARE(c->reader().stationCount(), 5000); // the old list stays whole
        QCOMPARE(c->reader().search(text(u"other"_s)).size(), 0);

        c->refreshNow();
        QVERIFY(finished.wait(30000));
        QVERIFY(!finished.last().at(0).toBool()); // 10 stations cannot replace 5000
        QCOMPARE(c->reader().stationCount(), 5000);
        QVERIFY(!c->isRefreshing());
    }

    // A server that sends one endless object, or far more stations than the directory has,
    // is a broken answer: reading stops early, with only a little kept in memory.
    void anOversizedAnswerIsRefused()
    {
        using radio_browser::ArrayStream;
        {
            ArrayStream stream;
            stream.feed("[{\"name\":\"");
            const QByteArray chunk(64 * 1024, 'a');
            for (qsizetype sent = 0; sent < ArrayStream::kLargestObject * 2 && !stream.hasError();
                 sent += chunk.size()) {
                stream.feed(chunk);
            }
            QVERIFY(stream.hasError());
            QVERIFY(stream.takeObjects().isEmpty());
        }
        {
            ArrayStream stream;
            stream.feed("[");
            QByteArray many;
            for (int i = 0; i < 1000; ++i) {
                many += "{\"a\":1},";
            }
            qsizetype taken = 0;
            for (int round = 0; round * 1000 <= ArrayStream::kMostObjects + 1000 && !stream.hasError(); ++round) {
                stream.feed(many);
                taken += stream.takeObjects().size();
            }
            QVERIFY(stream.hasError());
            QVERIFY(taken <= ArrayStream::kMostObjects);
        }
        {
            // A large but real station is read.
            ArrayStream stream;
            const QByteArray big = "[{\"tags\":\"" + QByteArray(16 * 1024, 'x') + "\"}]";
            stream.feed(big);
            QVERIFY(!stream.hasError());
            QVERIFY(stream.isFinished());
            QCOMPARE(stream.takeObjects().size(), 1);
        }

        // Through the refresh: the list in place stays.
        int served = 0;
        FakeDirectory server([&served](const FakeRequest& r) {
            if (r.path != u"/json/stations"_s) {
                return status(404);
            }
            if (++served == 1) {
                return ok(list(20));
            }
            QByteArray endless = list(20);
            endless.chop(1); // the closing bracket
            endless += ",{\"name\":\"" + QByteArray(ArrayStream::kLargestObject + 1024, 'b') + "\"}]";
            return ok(endless);
        });
        auto c = catalogue({server.url()});
        QVERIFY(c);
        QSignalSpy finished(c.get(), &Catalogue::refreshFinished);
        c->refreshNow();
        QVERIFY(finished.wait(30000));
        QVERIFY(finished.last().at(0).toBool());
        c->refreshNow();
        QVERIFY(finished.wait(30000));
        QVERIFY(!finished.last().at(0).toBool());
        QCOMPARE(c->reader().stationCount(), 20);
    }
};

QTEST_GUILESS_MAIN(TestCatalogueDirectory)
#include "tst_catalogue_directory.moc"
