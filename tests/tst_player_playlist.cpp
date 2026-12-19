#include "services/player/playlist.h"

#include <QSignalSpy>
#include <QTest>

#include "catalogue_fake_directory.h"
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

    void hlsVariants()
    {
        const QUrl base(u"https://cdn.example/live/master.m3u8"_s);
        const QByteArray tv = "#EXTM3U\n"
                              "#EXT-X-STREAM-INF:BANDWIDTH=1828000,CODECS=\"avc1.4d401f,mp4a.40.2\"\nhigh.m3u8\n"
                              "#EXT-X-STREAM-INF:BANDWIDTH=493000,CODECS=\"avc1.4d401f,mp4a.40.2\"\nlow.m3u8\n";
        QCOMPARE(playlist::hlsVariant(tv, base), QUrl(u"https://cdn.example/live/low.m3u8"_s));
        const QByteArray radio = "#EXTM3U\n"
                                 "#EXT-X-STREAM-INF:BANDWIDTH=32000,CODECS=\"mp4a.40.5\"\nr32.m3u8\n"
                                 "#EXT-X-STREAM-INF:BANDWIDTH=128000,CODECS=\"mp4a.40.2\"\nr128.m3u8\n"
                                 "#EXT-X-STREAM-INF:BANDWIDTH=900000,CODECS=\"avc1.42e01e,mp4a.40.2\"\nv.m3u8\n";
        QCOMPARE(playlist::hlsVariant(radio, base), QUrl(u"https://cdn.example/live/r128.m3u8"_s));
        QCOMPARE(playlist::hlsVariant(radio, base, true), QUrl(u"https://cdn.example/live/r32.m3u8"_s));
        // No codecs named: light ones are sound only.
        const QByteArray bare = "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=64000\na.m3u8\n"
                                "#EXT-X-STREAM-INF:BANDWIDTH=2500000\nb.m3u8\n";
        QCOMPARE(playlist::hlsVariant(bare, base), QUrl(u"https://cdn.example/live/a.m3u8"_s));
        // A separate audio rendition is the sound itself.
        const QByteArray rendition =
            "#EXTM3U\n#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"aac\",NAME=\"en\",DEFAULT=YES,URI=\"audio/en.m3u8\"\n"
            "#EXT-X-STREAM-INF:BANDWIDTH=1200000,CODECS=\"avc1.4d401f,mp4a.40.2\",AUDIO=\"aac\"\nvideo.m3u8\n";
        QCOMPARE(playlist::hlsVariant(rendition, base), QUrl(u"https://cdn.example/live/audio/en.m3u8"_s));
        // A media playlist is played as it is.
        QVERIFY(playlist::hlsVariant("#EXTM3U\n#EXT-X-TARGETDURATION:6\n#EXTINF:6,\nseg1.aac\n", base).isEmpty());
        // A variant that is no stream address is never chosen.
        const QByteArray local = "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=64000\nfile:///home/someone/a.m3u8\n"
                                 "#EXT-X-STREAM-INF:BANDWIDTH=96000\nlavfi://sine\n"
                                 "#EXT-X-STREAM-INF:BANDWIDTH=128000\nb.m3u8\n";
        QCOMPARE(playlist::hlsVariant(local, base), QUrl(u"https://cdn.example/live/b.m3u8"_s));
        const QByteArray audio =
            "#EXTM3U\n#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"aac\",NAME=\"en\",DEFAULT=YES,URI=\"fd://3\"\n"
            "#EXT-X-STREAM-INF:BANDWIDTH=64000,AUDIO=\"aac\"\nv.m3u8\n";
        QCOMPARE(playlist::hlsVariant(audio, base), QUrl(u"https://cdn.example/live/v.m3u8"_s));
    }

    void onlyStreamAddressesArePlayed_data()
    {
        QTest::addColumn<QString>("address");
        QTest::addColumn<bool>("stream");
        QTest::newRow("http") << u"http://radio.example/live"_s << true;
        QTest::newRow("https") << u"HTTPS://radio.example/live.aac"_s << true;
        QTest::newRow("mms") << u"mms://radio.example/live"_s << true;
        QTest::newRow("rtsp") << u"rtsp://radio.example/live"_s << true;
        QTest::newRow("rtmp") << u"rtmp://radio.example/live"_s << true;
        QTest::newRow("file") << u"file:///etc/passwd"_s << false;
        QTest::newRow("path") << u"/home/someone/music.mp3"_s << false;
        QTest::newRow("fd") << u"fd://0"_s << false;
        QTest::newRow("lavfi") << u"lavfi://sine"_s << false;
        QTest::newRow("memory") << u"memory://hello"_s << false;
        QTest::newRow("edl") << u"edl://a.mp3,0,10"_s << false;
        QTest::newRow("av") << u"av://lavfi:sine"_s << false;
        QTest::newRow("data") << u"data:audio/mpeg;base64,AAAA"_s << false;
        QTest::newRow("no host") << u"http:///live"_s << false;
    }

    void onlyStreamAddressesArePlayed()
    {
        QFETCH(QString, address);
        QFETCH(bool, stream);
        QCOMPARE(playlist::isStreamUrl(QUrl(address)), stream);
    }

    void plainListUnderAnyName()
    {
        // Named .asx, sent as one bare address (as some directories do).
        const QUrl base(u"https://www.example/play/listen-radio.asx"_s);
        QCOMPARE(playlist::parse("https://stm10.example.com.br:8282/live\n", playlist::Kind::Asx, base),
                 QList<QUrl>{QUrl(u"https://stm10.example.com.br:8282/live"_s)});
        QVERIFY(playlist::parse("<asx version=\"3.0\"></asx>", playlist::Kind::Asx, base).isEmpty());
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

        // The station's server learns nothing about the listener's languages.
        QList<testdata::FakeRequest> asked;
        testdata::FakeDirectory server([&asked](const testdata::FakeRequest& request) {
            asked << request;
            testdata::FakeReply reply;
            reply.body = "#EXTM3U\nhttp://radio.example/live\n";
            return reply;
        });
        resolver.resolve(QUrl(server.url().toString() + u"/live.m3u"_s));
        QVERIFY(resolved.wait(5000));
        QCOMPARE(asked.size(), 1);
        QCOMPARE(asked.first().acceptLanguage, QByteArray("en"));
    }
};

QTEST_GUILESS_MAIN(TestPlayerPlaylist)
#include "tst_player_playlist.moc"
