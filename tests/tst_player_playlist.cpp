#include "services/player/playlist.h"

#include <QSignalSpy>
#include <QTest>

#include "player_fake_station.h"

using namespace Qt::StringLiterals;
using namespace radiobird::services;

/// Playlist files stations hand out: their kinds, their entries, and fetching them.
class TestPlayerPlaylist : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void kinds_data()
    {
        QTest::addColumn<QUrl>("url");
        QTest::addColumn<int>("kind");
        QTest::newRow("m3u") << QUrl(u"http://a.example/live.m3u"_s) << int(playlist::Kind::M3u);
        QTest::newRow("M3U upper") << QUrl(u"http://a.example/LIVE.M3U?x=1"_s) << int(playlist::Kind::M3u);
        QTest::newRow("hls") << QUrl(u"https://a.example/index.m3u8"_s) << int(playlist::Kind::Hls);
        QTest::newRow("pls") << QUrl(u"http://a.example/listen.pls"_s) << int(playlist::Kind::Pls);
        QTest::newRow("asx") << QUrl(u"http://a.example/live.asx"_s) << int(playlist::Kind::Asx);
        QTest::newRow("wax") << QUrl(u"http://a.example/live.wax"_s) << int(playlist::Kind::Asx);
        QTest::newRow("xspf") << QUrl(u"http://a.example/live.xspf"_s) << int(playlist::Kind::Xspf);
        QTest::newRow("stream") << QUrl(u"http://a.example:8000/stream"_s) << int(playlist::Kind::None);
        QTest::newRow("mp3") << QUrl(u"http://a.example/live.mp3"_s) << int(playlist::Kind::None);
    }

    void kinds()
    {
        QFETCH(QUrl, url);
        QFETCH(int, kind);
        QCOMPARE(int(playlist::kindFromUrl(url)), kind);
        QCOMPARE(StreamResolver::needsResolving(url),
                 kind != int(playlist::Kind::None) && kind != int(playlist::Kind::Hls));
    }

    void contentKinds()
    {
        QCOMPARE(playlist::kindFromContent("[playlist]\nFile1=http://a/b", {}), playlist::Kind::Pls);
        QCOMPARE(playlist::kindFromContent("#EXTM3U\n#EXT-X-VERSION:3\n", {}), playlist::Kind::Hls);
        QCOMPARE(playlist::kindFromContent("#EXTM3U\nhttp://a/b\n", {}), playlist::Kind::M3u);
        QCOMPARE(playlist::kindFromContent("http://a/b\n", u"audio/x-mpegurl"_s), playlist::Kind::M3u);
        QCOMPARE(playlist::kindFromContent("<ASX version=\"3.0\">", {}), playlist::Kind::Asx);
        QCOMPARE(playlist::kindFromContent("\xFF\xFB\x90\x00", u"audio/mpeg"_s), playlist::Kind::None);
    }

    void parse_data()
    {
        QTest::addColumn<QByteArray>("body");
        QTest::addColumn<int>("kind");
        QTest::addColumn<QStringList>("urls");
        const QUrl base(u"http://radio.example/lists/live.m3u"_s);

        QTest::newRow("m3u") << QByteArray("#EXTM3U\r\n#EXTINF:-1,Jazz Cellar\r\nhttp://s1.example/live\r\n\r\n"
                                           "http://s2.example/live.aac\r\n")
                             << int(playlist::Kind::M3u)
                             << QStringList{u"http://s1.example/live"_s, u"http://s2.example/live.aac"_s};
        QTest::newRow("m3u relative") << QByteArray("stream.mp3\n../other/live\n") << int(playlist::Kind::M3u)
                                      << QStringList{u"http://radio.example/lists/stream.mp3"_s,
                                                     u"http://radio.example/other/live"_s};
        QTest::newRow("m3u drops files") << QByteArray("file:///etc/passwd\n/home/x.mp3\nhttp://ok.example/\n")
                                         << int(playlist::Kind::M3u)
                                         << QStringList{u"http://radio.example/home/x.mp3"_s,
                                                        u"http://ok.example/"_s};
        QTest::newRow("pls") << QByteArray("[playlist]\nNumberOfEntries=2\nFile2=http://b.example/2\n"
                                           "Title1=One\nfile1 = http://a.example/1\nLength1=-1\n")
                             << int(playlist::Kind::Pls)
                             << QStringList{u"http://a.example/1"_s, u"http://b.example/2"_s};
        QTest::newRow("asx") << QByteArray("<ASX version=\"3.0\"><Entry><Ref href=\"mms://a.example/live\"/>"
                                           "<REF HREF='http://b.example/live?a=1&amp;b=2'/></Entry></ASX>")
                             << int(playlist::Kind::Asx)
                             << QStringList{u"mms://a.example/live"_s, u"http://b.example/live?a=1&b=2"_s};
        QTest::newRow("xspf") << QByteArray("<playlist version=\"1\" xmlns=\"http://xspf.org/ns/0/\"><trackList>"
                                            "<track><location>http://a.example/live</location></track>"
                                            "</trackList></playlist>")
                              << int(playlist::Kind::Xspf) << QStringList{u"http://a.example/live"_s};
        QTest::newRow("icy scheme") << QByteArray("icy://a.example:8000/live\n") << int(playlist::Kind::M3u)
                                    << QStringList{u"http://a.example:8000/live"_s};
    }

    void parse()
    {
        QFETCH(QByteArray, body);
        QFETCH(int, kind);
        QFETCH(QStringList, urls);
        QStringList found;
        for (const QUrl& url :
             playlist::parse(body, playlist::Kind(kind), QUrl(u"http://radio.example/lists/live.m3u"_s))) {
            found.append(url.toString());
        }
        QCOMPARE(found, urls);
    }

    void resolvesOverHttp()
    {
        FakeStation station;
        QVERIFY(station.listen());
        station.servePlaylist(u"/live.pls"_s, "[playlist]\nFile1=" + station.url().toEncoded() + "\n",
                              "audio/x-scpls");
        station.servePlaylist(u"/empty.m3u"_s, "#EXTM3U\n", "audio/x-mpegurl");

        StreamResolver resolver;
        QSignalSpy resolved(&resolver, &StreamResolver::resolved);
        QSignalSpy failed(&resolver, &StreamResolver::failed);
        resolver.resolve(station.url(u"/live.pls"_s));
        QVERIFY(resolved.wait(5000));
        QCOMPARE(resolved.first().at(1).value<QList<QUrl>>(), QList<QUrl>{station.url()});

        resolver.resolve(station.url(u"/empty.m3u"_s));
        QVERIFY(failed.wait(5000));

        // Not a playlist by its name: answered at once, without a request.
        resolver.resolve(station.url());
        QVERIFY(resolved.wait(1000));
        QCOMPARE(resolved.last().at(1).value<QList<QUrl>>(), QList<QUrl>{station.url()});
    }
};

QTEST_GUILESS_MAIN(TestPlayerPlaylist)
#include "tst_player_playlist.moc"
