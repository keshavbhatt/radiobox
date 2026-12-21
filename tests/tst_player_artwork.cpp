#include "catalogue_fake_directory.h"
#include "player_fake_station.h"
#include "services/plain_request.h"
#include "services/player/recording_file.h"
#include "services/player/song_artwork.h"
#include "services/player/song_title.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobox::services;
using testdata::FakeDirectory;
using testdata::FakeReply;
using testdata::FakeRequest;

namespace {

constexpr int kWait = 10000;

QJsonObject release(const QString& group, const QString& type, const QStringList& secondary = {},
                    const QString& status = u"Official"_s)
{
    return QJsonObject{
        {u"id"_s, QString(u"release-of-"_s + group)},
        {u"status"_s, status},
        {u"release-group"_s, QJsonObject{{u"id"_s, group},
                                         {u"primary-type"_s, type},
                                         {u"secondary-types"_s, QJsonArray::fromStringList(secondary)}}},
    };
}

QByteArray answer(const QList<std::pair<int, QJsonArray>>& recordings)
{
    QJsonArray list;
    for (const auto& [score, releases] : recordings) {
        list.append(QJsonObject{{u"score"_s, score}, {u"releases"_s, releases}});
    }
    return QJsonDocument(QJsonObject{{u"recordings"_s, list}}).toJson();
}

const SongInfo kSong{.artist = u"Shreya Nair"_s, .title = u"Saawan Aaya"_s, .raw = {}};

} // namespace

/// Song covers: what is asked of MusicBrainz, which release group is tried first, the Cover
/// Art Archive answers, memory, and the cover embedded into recordings.
class TestPlayerArtwork : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void requestsAreHttp1()
    {
        // Qt 6.11 reads an HTTP/2 connection the server closed for being idle and warns
        // "QIODevice::read (QSslSocket): device not open" (tst_*_network fail on it).
        const QNetworkRequest request = radiobox::services::plainRequest(QUrl(u"https://musicbrainz.org/ws/2/recording"_s));
        QCOMPARE(request.attribute(QNetworkRequest::Http2AllowedAttribute).toBool(), false);
        QCOMPARE(request.rawHeader("Accept-Language"), QByteArray("en"));
    }

    void query()
    {
        QCOMPARE(SongArtwork::queryFor(
                     SongInfo{.artist = u" AC/DC "_s, .title = u"Back \"in\" Black"_s, .raw = {}}),
                 u"recording:\"Back \\\"in\\\" Black\" AND artist:\"AC/DC\""_s);
        QCOMPARE(SongArtwork::keyOf(SongInfo{.artist = u"ABBA"_s, .title = u"Waterloo  "_s, .raw = {}}),
                 SongArtwork::keyOf(SongInfo{.artist = u"abba"_s, .title = u"waterloo"_s, .raw = {}}));
    }

    void releaseGroupsBestFirst()
    {
        // A weak match is passed over; of the good one, the plain official album comes before
        // the compilation and the bootleg.
        const QByteArray json = answer({
            {60, QJsonArray{release(u"weak"_s, u"Album"_s)}},
            {100,
             QJsonArray{release(u"hits"_s, u"Album"_s, {u"Compilation"_s}),
                        release(u"boot"_s, u"Album"_s, {}, u"Bootleg"_s), release(u"album"_s, u"Album"_s),
                        release(u"album"_s, u"Album"_s), release(u"other"_s, u"Other"_s)}},
        });
        QCOMPARE(SongArtwork::releaseGroups(json), (QStringList{u"album"_s, u"boot"_s, u"hits"_s}));
        QCOMPARE(SongArtwork::releaseGroups(json, 5).size(), 4);
        QVERIFY(
            SongArtwork::releaseGroups(answer({{80, QJsonArray{release(u"x"_s, u"Album"_s)}}})).isEmpty());
        QVERIFY(SongArtwork::releaseGroups("not json").isEmpty());
    }

    void findsTheCoverAndRemembersIt()
    {
        const QByteArray jpeg = playerTestFile(u"cover.jpg"_s);
        QVERIFY(!jpeg.isEmpty());
        FakeDirectory server([&jpeg](const FakeRequest& request) {
            if (request.path == u"/ws/2/recording") {
                return FakeReply{.status = 200,
                                 .body = answer({{100, QJsonArray{release(u"nocover"_s, u"Album"_s),
                                                                  release(u"single"_s, u"Single"_s)}}}),
                                 .delayMs = 0,
                                 .cutShort = false,
                                 .neverAnswer = false};
            }
            if (request.path == u"/release-group/single/front-500") {
                return FakeReply{
                    .status = 200, .body = jpeg, .delayMs = 0, .cutShort = false, .neverAnswer = false};
            }
            return FakeReply{
                .status = 404, .body = {}, .delayMs = 0, .cutShort = false, .neverAnswer = false};
        });
        QTemporaryDir folder;
        SongArtwork artwork;
        artwork.setUserAgent("Radiobox/test ( test@example.invalid )");
        artwork.setServers(server.url(), server.url());
        artwork.setCacheFolder(folder.filePath(u"covers"_s));
        QSignalSpy found(&artwork, &SongArtwork::found);

        artwork.lookUp(kSong);
        QVERIFY(found.wait(kWait));
        const auto art = found.first().first().value<SongArtwork::Art>();
        QCOMPARE(art.song, kSong);
        QCOMPARE(art.image, jpeg);
        QCOMPARE(art.mimeType, QByteArray("image/jpeg"));
        QVERIFY(art.url.isLocalFile());
        QVERIFY(art.url.toLocalFile().startsWith(folder.filePath(u"covers/"_s)));
        QFile saved(art.url.toLocalFile());
        QVERIFY(saved.open(QIODevice::ReadOnly));
        QCOMPARE(saved.readAll(), jpeg);

        const QList<FakeRequest> asked = server.requests();
        QCOMPARE(asked.size(), 3);
        QCOMPARE(asked.at(0).query.queryItemValue(u"query"_s, QUrl::FullyDecoded),
                 u"recording:\"Saawan Aaya\" AND artist:\"Shreya Nair\""_s);
        QCOMPARE(asked.at(0).userAgent, QByteArray("Radiobox/test ( test@example.invalid )"));
        for (const FakeRequest& request : std::as_const(asked)) {
            QCOMPARE(request.acceptLanguage, QByteArray("en"));
        }
        // The album has no cover (404): the single is tried next.
        QCOMPARE(asked.at(1).path, u"/release-group/nocover/front-500"_s);
        QCOMPARE(asked.at(2).path, u"/release-group/single/front-500"_s);

        // Asked again, in other case: from memory, after lookUp() returns.
        found.clear();
        artwork.lookUp(SongInfo{.artist = u"shreya nair"_s, .title = u"SAAWAN AAYA"_s, .raw = {}});
        QCOMPARE(found.count(), 0);
        QVERIFY(found.wait(kWait));
        QCOMPARE(found.first().first().value<SongArtwork::Art>().image, jpeg);
        QCOMPARE(server.requests().size(), 3);
        QVERIFY(artwork.known(kSong) != nullptr);
    }

    // A station that sends "Title - Artist - Album" is known to MusicBrainz only the other way
    // round: asked again title first, and the answer says so.
    void triedTitleFirstWhenNothingIsFound()
    {
        const QByteArray jpeg = playerTestFile(u"cover.jpg"_s);
        QStringList queries;
        FakeDirectory server([&jpeg, &queries](const FakeRequest& request) {
            if (request.path == u"/ws/2/recording") {
                const QString query = request.query.queryItemValue(u"query"_s, QUrl::FullyDecoded);
                queries << query;
                const bool known = query == u"recording:\"Bells and Dust\" AND artist:\"La Mano Sinistra\""_s;
                return FakeReply{.status = 200,
                                 .body = answer(known ? QList<std::pair<int, QJsonArray>>{{100, QJsonArray{release(u"g"_s, u"Album"_s)}}}
                                                      : QList<std::pair<int, QJsonArray>>{}),
                                 .delayMs = 0,
                                 .cutShort = false,
                                 .neverAnswer = false};
            }
            return FakeReply{.status = 200, .body = jpeg, .delayMs = 0, .cutShort = false, .neverAnswer = false};
        });
        SongArtwork artwork;
        artwork.setServers(server.url(), server.url());
        QSignalSpy found(&artwork, &SongArtwork::found);
        const SongInfo sent{.artist = u"Bells and Dust"_s, .title = u"La Mano Sinistra - Omelas"_s, .raw = {}};
        artwork.lookUp(sent);
        QVERIFY(found.wait(kWait));
        auto art = found.takeFirst().first().value<SongArtwork::Art>();
        QCOMPARE(art.song, sent);
        QCOMPARE(art.match, TitleOrder::Match::TitleFirst);
        QCOMPARE(art.image, jpeg);
        QCOMPARE(queries.size(), 2);

        // Known as sent: no second question.
        queries.clear();
        const SongInfo plain{.artist = u"La Mano Sinistra"_s, .title = u"Bells and Dust"_s, .raw = {}};
        artwork.lookUp(plain);
        QVERIFY(found.wait(kWait));
        art = found.takeFirst().first().value<SongArtwork::Art>();
        QCOMPARE(art.match, TitleOrder::Match::AsSent);
        QCOMPARE(queries.size(), 1);

        // Known neither way: no cover, and nothing learnt.
        queries.clear();
        artwork.lookUp(SongInfo{.artist = u"Nobody"_s, .title = u"Nothing"_s, .raw = {}});
        QVERIFY(found.wait(kWait));
        art = found.takeFirst().first().value<SongArtwork::Art>();
        QVERIFY(art.isNull());
        QCOMPARE(art.match, TitleOrder::Match::None);
        QCOMPARE(queries.size(), 2);
    }

    // Owner, 2026-12-20: more sources for covers. An answer is believed only when it names
    // the song.
    void sameSongDespiteSpelling()
    {
        const SongInfo song{.artist = u"Beyonce, Jay-Z"_s, .title = u"Crazy in Love"_s, .raw = {}};
        QVERIFY(SongArtwork::sameSong(song, u"Beyoncé"_s, u"Crazy In Love (feat. JAY-Z)"_s));
        QVERIFY(SongArtwork::sameSong(song, u"Beyonce & Jay-Z"_s, u"Crazy in Love - Radio Edit"_s));
        QVERIFY(SongArtwork::sameSong(SongInfo{.artist = u"Daft Punk feat. Pharrell"_s, .title = u"Get Lucky"_s, .raw = {}},
                                      u"Daft Punk"_s, u"Get Lucky (Radio Edit)"_s));
        QVERIFY(!SongArtwork::sameSong(song, u"Beyonce"_s, u"Halo"_s));
        QVERIFY(!SongArtwork::sameSong(song, u"Crazy Town"_s, u"Crazy in Love"_s));
        QVERIFY(!SongArtwork::sameSong(SongInfo{.artist = u"Muse"_s, .title = u"Up"_s, .raw = {}}, u"Muse"_s, u"Uprising"_s));
    }

    void otherSearchesWhenMusicBrainzHasNone()
    {
        const QByteArray jpeg = playerTestFile(u"cover.jpg"_s);
        QStringList asked;
        QString base;
        bool iTunesKnows = true;
        FakeDirectory server([&](const FakeRequest& request) {
            asked << request.path;
            const auto reply = [](int status, const QByteArray& body) {
                return FakeReply{.status = status, .body = body, .delayMs = 0, .cutShort = false, .neverAnswer = false};
            };
            if (request.path == u"/ws/2/recording") {
                return reply(200, answer({}));
            }
            if (request.path == u"/itunes/search") {
                QJsonArray results{QJsonObject{{u"artistName"_s, u"Someone Else"_s}, {u"trackName"_s, u"Saawan Aaya"_s},
                                               {u"artworkUrl100"_s, QString(base + u"/art/wrong/100x100bb.jpg"_s)}}};
                if (iTunesKnows) {
                    results.append(QJsonObject{{u"artistName"_s, u"Shreya Nair"_s}, {u"trackName"_s, u"Saawan Aaya (Remastered)"_s},
                                               {u"artworkUrl100"_s, QString(base + u"/art/it/100x100bb.jpg"_s)}});
                }
                return reply(200, QJsonDocument(QJsonObject{{u"results"_s, results}}).toJson());
            }
            if (request.path == u"/deezer/search") {
                const QJsonArray data{QJsonObject{{u"title"_s, u"Saawan Aaya"_s},
                                                  {u"artist"_s, QJsonObject{{u"name"_s, u"Shreya Nair"_s}}},
                                                  {u"album"_s, QJsonObject{{u"cover_big"_s, QString(base + u"/art/dz.jpg"_s)}}}}};
                return reply(200, QJsonDocument(QJsonObject{{u"data"_s, data}}).toJson());
            }
            if (request.path == u"/art/it/500x500bb.jpg" || request.path == u"/art/dz.jpg") {
                return reply(200, jpeg);
            }
            return reply(404, {});
        });
        base = server.url().toString();
        SongArtwork artwork;
        artwork.setServers(server.url(), server.url(), QUrl(base + u"/itunes"_s), QUrl(base + u"/deezer"_s));
        QSignalSpy found(&artwork, &SongArtwork::found);

        // Not known to MusicBrainz either way: iTunes, its second answer, made 500 px.
        artwork.lookUp(kSong);
        QVERIFY(found.wait(kWait));
        auto art = found.takeFirst().first().value<SongArtwork::Art>();
        QCOMPARE(art.image, jpeg);
        QCOMPARE(art.source, u"iTunes"_s);
        QVERIFY(asked.contains(u"/art/it/500x500bb.jpg"_s));
        QVERIFY(!asked.contains(u"/art/wrong/500x500bb.jpg"_s));
        QVERIFY(!asked.contains(u"/deezer/search"_s));

        // iTunes has only another artist's song: Deezer's.
        iTunesKnows = false;
        asked.clear();
        artwork.lookUp(SongInfo{.artist = u"Shreya Nair"_s, .title = u"Saawan Aaya Live"_s, .raw = {}});
        QVERIFY(found.wait(kWait));
        art = found.takeFirst().first().value<SongArtwork::Art>();
        QCOMPARE(art.source, u"Deezer"_s);
        QVERIFY(asked.contains(u"/deezer/search"_s));
    }

    // The words naming a version go only where they do: a remix, an edit, a live take.
    void withoutVersion_data()
    {
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("plain");
        QTest::newRow("rmx") << u"Take A Moment (Morph rmx)"_s << u"Take A Moment"_s;
        QTest::newRow("remix") << u"Blue Monday (Extended Remix)"_s << u"Blue Monday"_s;
        QTest::newRow("square") << u"Strobe [Club Edit]"_s << u"Strobe"_s;
        QTest::newRow("dash") << u"Song For You - Radio Edit"_s << u"Song For You"_s;
        QTest::newRow("remastered") << u"Heroes (2017 Remastered Version)"_s << u"Heroes"_s;
        QTest::newRow("live") << u"Wonderwall (Live at Knebworth)"_s << u"Wonderwall"_s;
        QTest::newRow("part of the name") << u"Hey (I Miss You)"_s << u"Hey (I Miss You)"_s;
        QTest::newRow("a word inside") << u"Mixed Feelings"_s << u"Mixed Feelings"_s;
        QTest::newRow("dash in the name") << u"Love - Hate"_s << u"Love - Hate"_s;
        QTest::newRow("nothing left") << u"(Remix)"_s << u"(Remix)"_s;
    }

    void withoutVersion()
    {
        QFETCH(QString, title);
        QFETCH(QString, plain);
        QCOMPARE(songtitle::withoutVersion(title), plain);
    }

    // Nothing for a remix anywhere: once more for the song itself, and its cover is the remix's,
    // kept under the remix's name (owner, 2026-12-21: "Take A Moment (Morph rmx)").
    void aRemixGetsTheSongsCover()
    {
        const QByteArray jpeg = playerTestFile(u"cover.jpg"_s);
        QStringList terms;
        QString base;
        FakeDirectory server([&](const FakeRequest& request) {
            const auto reply = [](int status, const QByteArray& body) {
                return FakeReply{.status = status, .body = body, .delayMs = 0, .cutShort = false, .neverAnswer = false};
            };
            if (request.path == u"/ws/2/recording") {
                return reply(200, answer({}));
            }
            if (request.path == u"/itunes/search") {
                const QString term = request.query.queryItemValue(u"term"_s, QUrl::FullyDecoded);
                terms << term;
                QJsonArray results;
                if (!term.contains(u"rmx"_s)) {
                    results.append(QJsonObject{{u"artistName"_s, u"Armin van Buuren"_s}, {u"trackName"_s, u"Take a Moment"_s},
                                               {u"artworkUrl100"_s, QString(base + u"/art/it/100x100bb.jpg"_s)}});
                }
                return reply(200, QJsonDocument(QJsonObject{{u"results"_s, results}}).toJson());
            }
            if (request.path == u"/deezer/search") {
                return reply(200, QJsonDocument(QJsonObject{{u"data"_s, QJsonArray{}}}).toJson());
            }
            if (request.path == u"/art/it/500x500bb.jpg") {
                return reply(200, jpeg);
            }
            return reply(404, {});
        });
        base = server.url().toString();
        SongArtwork artwork;
        artwork.setServers(server.url(), server.url(), QUrl(base + u"/itunes"_s), QUrl(base + u"/deezer"_s));
        QSignalSpy found(&artwork, &SongArtwork::found);
        const SongInfo remix{.artist = u"ARMIN VAN BUUREN"_s, .title = u"Take A Moment (Morph rmx)"_s, .raw = {}};
        artwork.lookUp(remix);
        QVERIFY(found.wait(kWait * 2));
        const auto art = found.takeFirst().first().value<SongArtwork::Art>();
        QCOMPARE(art.image, jpeg);
        QCOMPARE(art.song.title, remix.title);
        QCOMPARE(terms.size(), 2);
        QVERIFY(terms.first().contains(u"(Morph rmx)"_s));
        QCOMPARE(terms.last(), u"ARMIN VAN BUUREN Take A Moment"_s);
        QVERIFY(artwork.known(remix) != nullptr);
    }

    void deezerWhenITunesHasNone()
    {
        const QByteArray jpeg = playerTestFile(u"cover.jpg"_s);
        QString base;
        FakeDirectory server([&](const FakeRequest& request) {
            const auto reply = [](int status, const QByteArray& body) {
                return FakeReply{.status = status, .body = body, .delayMs = 0, .cutShort = false, .neverAnswer = false};
            };
            if (request.path == u"/ws/2/recording") {
                return reply(503, {});
            }
            if (request.path == u"/itunes/search") {
                return reply(200, QByteArray(R"({"results":[]})"));
            }
            if (request.path == u"/deezer/search") {
                const QJsonArray data{QJsonObject{{u"title"_s, u"Saawan Aaya"_s},
                                                  {u"artist"_s, QJsonObject{{u"name"_s, u"Shreya Nair"_s}}},
                                                  {u"album"_s, QJsonObject{{u"cover_big"_s, QString(base + u"/art/dz.jpg"_s)}}}}};
                return reply(200, QJsonDocument(QJsonObject{{u"data"_s, data}}).toJson());
            }
            if (request.path == u"/art/dz.jpg") {
                return reply(200, jpeg);
            }
            return reply(404, {});
        });
        base = server.url().toString();
        SongArtwork artwork;
        artwork.setServers(server.url(), server.url(), QUrl(base + u"/itunes"_s), QUrl(base + u"/deezer"_s));
        QSignalSpy found(&artwork, &SongArtwork::found);
        // MusicBrainz busy: the others are asked all the same.
        artwork.lookUp(kSong);
        QVERIFY(found.wait(kWait));
        const auto art = found.takeFirst().first().value<SongArtwork::Art>();
        QCOMPARE(art.image, jpeg);
        QCOMPARE(art.source, u"Deezer"_s);
        QVERIFY(artwork.known(kSong) != nullptr);
    }

    void noCoverAndNoArtist()
    {
        int searches = 0;
        FakeDirectory server([&searches](const FakeRequest& request) {
            if (request.path == u"/ws/2/recording") {
                ++searches;
                return FakeReply{.status = 200,
                                 .body = answer({{95, QJsonArray{release(u"a"_s, u"Album"_s)}}}),
                                 .delayMs = 0,
                                 .cutShort = false,
                                 .neverAnswer = false};
            }
            return FakeReply{
                .status = 404, .body = {}, .delayMs = 0, .cutShort = false, .neverAnswer = false};
        });
        SongArtwork artwork;
        artwork.setServers(server.url(), server.url());
        QSignalSpy found(&artwork, &SongArtwork::found);

        // A title alone is not looked up.
        artwork.lookUp(SongInfo{.artist = {}, .title = u"Morning Show"_s, .raw = {}});
        QVERIFY(found.wait(kWait));
        QVERIFY(found.takeFirst().first().value<SongArtwork::Art>().isNull());
        QCOMPARE(searches, 0);

        // Every group 404: no cover, remembered as such.
        artwork.lookUp(kSong);
        QVERIFY(found.wait(kWait));
        QVERIFY(found.takeFirst().first().value<SongArtwork::Art>().isNull());
        artwork.lookUp(kSong);
        QVERIFY(found.wait(kWait));
        QCOMPARE(searches, 1);
    }

    void busyServerIsAskedAgain()
    {
        int searches = 0;
        FakeDirectory server([&searches](const FakeRequest&) {
            ++searches;
            return FakeReply{
                .status = 503, .body = {}, .delayMs = 0, .cutShort = false, .neverAnswer = false};
        });
        SongArtwork artwork;
        artwork.setServers(server.url(), server.url());
        QSignalSpy found(&artwork, &SongArtwork::found);
        artwork.lookUp(kSong);
        QVERIFY(found.wait(kWait));
        QVERIFY(found.takeFirst().first().value<SongArtwork::Art>().isNull());
        QVERIFY(artwork.known(kSong) == nullptr);
        // Not remembered, and asked no sooner than a second after the last search.
        QElapsedTimer clock;
        clock.start();
        artwork.lookUp(kSong);
        QVERIFY(found.wait(kWait));
        QCOMPARE(searches, 2);
        QVERIFY2(clock.elapsed() >= 900, qPrintable(QString::number(clock.elapsed())));
    }

    void coversCacheIsTrimmed()
    {
        QTemporaryDir dir;
        const QString folder = dir.filePath(u"covers"_s);
        QVERIFY(QDir().mkpath(folder));
        const auto make = [&folder](const QString& name, qint64 bytes, const QDateTime& when) {
            QFile file(QDir(folder).filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            QVERIFY(file.resize(bytes));
            QVERIFY(file.setFileTime(when, QFileDevice::FileModificationTime));
        };
        const QDateTime now = QDateTime::currentDateTime();
        // A cover not looked at for long goes; recent ones beyond the limit go oldest first.
        make(u"old.jpg"_s, 1000, now.addDays(-200));
        const int many = int(SongArtwork::kCacheBytes / (1024 * 1024)) + 5;
        for (int i = 0; i < many; ++i) {
            make(u"c%1.jpg"_s.arg(i), 1024 * 1024, now.addSecs(-3600 - i));
        }
        make(u"notes.txt"_s, 10, now.addDays(-400));

        SongArtwork artwork;
        artwork.setCacheFolder(folder);
        QTRY_VERIFY_WITH_TIMEOUT(!QFile::exists(QDir(folder).filePath(u"old.jpg"_s)), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!QFile::exists(QDir(folder).filePath(u"c%1.jpg"_s.arg(many - 1))), 5000);
        qint64 total = 0;
        for (const QFileInfo& file : QDir(folder).entryInfoList({u"*.jpg"_s, u"*.png"_s}, QDir::Files)) {
            total += file.size();
        }
        QVERIFY(total <= SongArtwork::kCacheBytes);
        QVERIFY(QFile::exists(QDir(folder).filePath(u"c0.jpg"_s)));
        QVERIFY(QFile::exists(QDir(folder).filePath(u"notes.txt"_s)));
    }

    void coverInMp3Tags()
    {
        if (QStandardPaths::findExecutable(u"ffprobe"_s).isEmpty()) {
            QSKIP("ffprobe not found");
        }
        QTemporaryDir folder;
        const QString path = folder.filePath(u"song.mp3"_s);
        QFile out(path);
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(playerTestFile(u"tone-1k.mp3"_s));
        out.close();
        RecordingInfo info;
        info.title = u"Saawan Aaya"_s;
        info.artist = u"Shreya Nair"_s;
        info.stationName = u"Bollywood Gold"_s;
        QVERIFY(recordingfile::writeTags(path, info, playerTestFile(u"cover.jpg"_s)));

        QProcess ffprobe;
        ffprobe.start(u"ffprobe"_s,
                      {u"-v"_s, u"error"_s, u"-show_entries"_s,
                       u"stream=codec_name,codec_type:stream_disposition=attached_pic:format_tags"_s,
                       u"-of"_s, u"json"_s, path});
        QVERIFY(ffprobe.waitForFinished(20000));
        const QJsonObject root = QJsonDocument::fromJson(ffprobe.readAllStandardOutput()).object();
        const QJsonArray streams = root.value(u"streams").toArray();
        QCOMPARE(streams.size(), 2);
        QCOMPARE(streams.at(0).toObject().value(u"codec_name").toString(), u"mp3"_s);
        const QJsonObject picture = streams.at(1).toObject();
        QCOMPARE(picture.value(u"codec_name").toString(), u"mjpeg"_s);
        QCOMPARE(picture.value(u"disposition").toObject().value(u"attached_pic").toInt(), 1);
        QCOMPARE(root.value(u"format").toObject().value(u"tags").toObject().value(u"title").toString(),
                 u"Saawan Aaya"_s);
    }
};

QTEST_GUILESS_MAIN(TestPlayerArtwork)
#include "tst_player_artwork.moc"
