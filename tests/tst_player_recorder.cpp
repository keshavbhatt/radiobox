#include "services/player/mpv_library.h"
#include "services/player/player.h"
#include "services/player/recorder.h"
#include "services/player/recordings_index.h"
#include "services/player/song_artwork.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QElapsedTimer>
#include <QTemporaryDir>
#include <QTest>

#include "catalogue_fake_directory.h"
#include "player_fake_station.h"

using namespace Qt::StringLiterals;
using namespace radiobox::services;

namespace {

constexpr int kWait = 20000;

Station stationOf(const QUrl& url, const QString& name)
{
    Station station;
    station.id = name;
    station.name = name;
    station.streams.append(StationStream{.url = url, .codec = {}, .bitrateKbps = 0});
    return station;
}

/// ffprobe's view of a file: format duration and tags, the codec and whether it decodes.
struct Probe
{
    bool ok = false;
    double seconds = 0.0;
    QString codec;
    QJsonObject tags;
};

Probe probe(const QString& path)
{
    Probe out;
    QProcess ffprobe;
    ffprobe.start(u"ffprobe"_s, {u"-v"_s, u"error"_s, u"-show_entries"_s, u"format=duration:format_tags:stream=codec_name"_s,
                                 u"-of"_s, u"json"_s, path});
    if (!ffprobe.waitForFinished(20000) || ffprobe.exitCode() != 0) {
        return out;
    }
    const QJsonObject root = QJsonDocument::fromJson(ffprobe.readAllStandardOutput()).object();
    out.seconds = root.value(u"format").toObject().value(u"duration").toString().toDouble();
    out.tags = root.value(u"format").toObject().value(u"tags").toObject();
    out.codec = root.value(u"streams").toArray().first().toObject().value(u"codec_name").toString();
    // Decoding the whole file must report no error.
    QProcess ffmpeg;
    ffmpeg.start(u"ffmpeg"_s, {u"-v"_s, u"error"_s, u"-i"_s, path, u"-f"_s, u"null"_s, u"-"_s});
    out.ok = ffmpeg.waitForFinished(20000) && ffmpeg.exitCode() == 0 && ffmpeg.readAllStandardError().isEmpty();
    return out;
}

QString tag(const Probe& probe, const QString& key)
{
    for (auto it = probe.tags.begin(); it != probe.tags.end(); ++it) {
        if (it.key().compare(key, Qt::CaseInsensitive) == 0) {
            return it.value().toString();
        }
    }
    return {};
}

} // namespace

/// Recording on its own connection: one file per song cut where the title changes, with a
/// margin, named and tagged; a whole recording; adverts left out; recording one station while
/// the player plays another. Files are checked with ffprobe when it is installed.
class TestPlayerRecorder : public QObject
{
    Q_OBJECT

private:
    bool m_probe = false;

    static RecordingOptions options(const QString& folder)
    {
        RecordingOptions options;
        options.folder = folder;
        options.marginSeconds = 1;
        options.skipIncompleteFirst = true;
        return options;
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (MpvLibrary::instance() == nullptr) {
            QSKIP(qPrintable(u"libmpv not found: "_s + MpvLibrary::lastError()));
        }
        m_probe = !QStandardPaths::findExecutable(u"ffprobe"_s).isEmpty() &&
                  !QStandardPaths::findExecutable(u"ffmpeg"_s).isEmpty();
        if (!m_probe) {
            qWarning("ffprobe not found: files are checked for size only");
        }
    }

    void perSongFilesCutOnTitleChange_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<QByteArray>("type");
        QTest::addColumn<QString>("extension");
        QTest::addColumn<QString>("codec");
        QTest::newRow("mp3") << u"tone-1k.mp3"_s << QByteArray("audio/mpeg") << u"mp3"_s << u"mp3"_s;
        QTest::newRow("aac") << u"tone-1k.aac"_s << QByteArray("audio/aac") << u"m4a"_s << u"aac"_s;
    }

    void perSongFilesCutOnTitleChange()
    {
        QFETCH(QString, file);
        QFETCH(QByteArray, type);
        QFETCH(QString, extension);
        QFETCH(QString, codec);

        FakeStation station;
        station.setAudio(playerTestFile(file), type, 4000);
        station.setTitle("Artist A - Song A");
        QVERIFY(station.listen());
        QTemporaryDir folder;

        Recorder recorder;
        QSignalSpy finished(&recorder, &Recorder::recordingFinished);
        QSignalSpy stopped(&recorder, &Recorder::stopped);
        QVERIFY(recorder.start(stationOf(station.url(), u"Test FM"_s), options(folder.path())));
        QTRY_COMPARE_WITH_TIMEOUT(recorder.state(), Recorder::State::Recording, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(recorder.song().title, u"Song A"_s, kWait);

        // Song B plays about five seconds, then an advert, then Song C until Stop.
        station.setTitle("Artist B - Song \xC3\xB6 / B");
        QTRY_COMPARE_WITH_TIMEOUT(recorder.song().artist, u"Artist B"_s, kWait);
        QTest::qWait(5000);
        station.setTitle("Advertisement");
        QTRY_VERIFY_WITH_TIMEOUT(recorder.song().isEmpty(), kWait);
        QTest::qWait(2000);
        station.setTitle("Artist C - Song C");
        QTRY_COMPARE_WITH_TIMEOUT(recorder.song().artist, u"Artist C"_s, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        QTest::qWait(2000);
        QVERIFY(recorder.elapsedSeconds() > 5);
        recorder.stop();
        QVERIFY(stopped.wait(kWait));
        QCOMPARE(recorder.state(), Recorder::State::Idle);

        // Song A joined in its middle is left out; the advert gives no file; C was cut by Stop.
        QCOMPARE(finished.count(), 2);
        const auto song = finished.at(0).first().value<RecordingInfo>();
        QCOMPARE(song.path, folder.filePath(u"Artist B - Song \u00F6 B."_s + extension));
        QCOMPARE(song.artist, u"Artist B"_s);
        QCOMPARE(song.title, u"Song \u00F6 / B"_s);
        QCOMPARE(song.stationName, u"Test FM"_s);
        QVERIFY(song.complete);
        QVERIFY(song.bytes > 0);
        // About five seconds of song with a second before and after.
        QVERIFY2(song.seconds > 5.0 && song.seconds < 10.5, qPrintable(QString::number(song.seconds)));
        const auto last = finished.at(1).first().value<RecordingInfo>();
        QCOMPARE(last.path, folder.filePath(u"Artist C - Song C (incomplete)."_s + extension));
        QVERIFY(!last.complete);
        // No temporary file is left behind.
        QCOMPARE(QDir(folder.path()).entryList(QDir::Files | QDir::Hidden).size(), 2);

        if (m_probe) {
            const Probe probed = probe(song.path);
            QVERIFY2(probed.ok, qPrintable(song.path));
            QCOMPARE(probed.codec, codec);
            qInfo() << extension << "song file" << probed.seconds << "s, recorder said" << song.seconds << "s";
            QVERIFY(std::abs(probed.seconds - song.seconds) < 2.0);
            QCOMPARE(tag(probed, u"title"_s), u"Song \u00F6 / B"_s);
            QCOMPARE(tag(probed, u"artist"_s), u"Artist B"_s);
            QCOMPARE(tag(probed, u"album"_s), u"Test FM"_s);
            QVERIFY(probe(last.path).ok);
        }
    }

    void songFilesCarryTheCover_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<QByteArray>("type");
        QTest::newRow("mp3") << u"tone-1k.mp3"_s << QByteArray("audio/mpeg");
        QTest::newRow("aac") << u"tone-1k.aac"_s << QByteArray("audio/aac");
    }

    void songFilesCarryTheCover()
    {
        QFETCH(QString, file);
        QFETCH(QByteArray, type);
        if (!m_probe) {
            QSKIP("ffprobe not found");
        }
        const QByteArray jpeg = playerTestFile(u"cover.jpg"_s);
        testdata::FakeDirectory covers([&jpeg](const testdata::FakeRequest& request) {
            testdata::FakeReply reply;
            if (request.path == u"/ws/2/recording") {
                reply.body = R"({"recordings": [{"score": 100, "releases": [{"status": "Official",
                                 "release-group": {"id": "b", "primary-type": "Album"}}]}]})";
            } else if (request.path == u"/release-group/b/front-500") {
                reply.body = jpeg;
            } else {
                reply.status = 404;
            }
            return reply;
        });
        SongArtwork artwork;
        artwork.setServers(covers.url(), covers.url());

        FakeStation station;
        station.setAudio(playerTestFile(file), type, 4000);
        station.setTitle("Artist A - Song A");
        QVERIFY(station.listen());
        QTemporaryDir folder;
        Recorder recorder;
        recorder.setArtwork(&artwork);
        QSignalSpy finished(&recorder, &Recorder::recordingFinished);
        QSignalSpy stopped(&recorder, &Recorder::stopped);
        QVERIFY(recorder.start(stationOf(station.url(), u"Test FM"_s), options(folder.path())));
        QTRY_COMPARE_WITH_TIMEOUT(recorder.state(), Recorder::State::Recording, kWait);
        station.setTitle("Artist B - Song B");
        QTRY_COMPARE_WITH_TIMEOUT(recorder.song().artist, u"Artist B"_s, kWait);
        QTest::qWait(3000);
        station.setTitle("Artist C - Song C");
        QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, kWait);
        recorder.stop();
        QVERIFY(stopped.wait(kWait));

        const auto song = finished.at(0).first().value<RecordingInfo>();
        QCOMPARE(song.title, u"Song B"_s);
        QProcess ffprobe;
        ffprobe.start(u"ffprobe"_s, {u"-v"_s, u"error"_s, u"-show_entries"_s,
                                     u"stream=codec_type:stream_disposition=attached_pic"_s, u"-of"_s, u"json"_s,
                                     song.path});
        QVERIFY(ffprobe.waitForFinished(20000));
        const QJsonArray streams =
            QJsonDocument::fromJson(ffprobe.readAllStandardOutput()).object().value(u"streams").toArray();
        QVERIFY2(std::ranges::any_of(streams,
                                     [](const QJsonValue& stream) {
                                         return stream.toObject()
                                                    .value(u"disposition")
                                                    .toObject()
                                                    .value(u"attached_pic")
                                                    .toInt() == 1;
                                     }),
                 qPrintable(song.path));
        QVERIFY(probe(song.path).ok);
    }

    void keepsTheFirstSongWhenAsked()
    {
        FakeStation station;
        station.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 4000);
        station.setTitle("Artist A - Song A");
        QVERIFY(station.listen());
        QTemporaryDir folder;
        Recorder recorder;
        QSignalSpy finished(&recorder, &Recorder::recordingFinished);
        QSignalSpy stopped(&recorder, &Recorder::stopped);
        RecordingOptions keep = options(folder.path());
        keep.skipIncompleteFirst = false;
        keep.songPattern = u"{station}/{artist} - {title}"_s;
        QVERIFY(recorder.start(stationOf(station.url(), u"Test FM"_s), keep));
        QTRY_COMPARE_WITH_TIMEOUT(recorder.state(), Recorder::State::Recording, kWait);
        QTest::qWait(3000);
        recorder.stop();
        QVERIFY(stopped.wait(kWait));
        QCOMPARE(finished.count(), 1);
        const auto info = finished.first().first().value<RecordingInfo>();
        QCOMPARE(info.path, folder.filePath(u"Test FM/Artist A - Song A (incomplete).mp3"_s));
        QVERIFY(!info.complete);
    }

    // Seen on CI: the stream's first title came after the recording had begun, was taken for
    // a new song, and the song joined in its middle was kept as "(incomplete)" though the
    // recording was to leave it out. The first title names the song already playing.
    void aLateFirstTitleIsTheSongAlreadyPlaying_data()
    {
        QTest::addColumn<bool>("skip");
        QTest::newRow("left out") << true;
        QTest::newRow("kept") << false;
    }

    void aLateFirstTitleIsTheSongAlreadyPlaying()
    {
        QFETCH(bool, skip);
        FakeStation station;
        station.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 4000);
        station.setMetaInterval(2000);
        station.setTitle("Artist A - Song A");
        station.setTitleDelay(8);
        QVERIFY(station.listen());
        QTemporaryDir folder;
        Recorder recorder;
        QSignalSpy finished(&recorder, &Recorder::recordingFinished);
        QSignalSpy stopped(&recorder, &Recorder::stopped);
        RecordingOptions given = options(folder.path());
        given.skipIncompleteFirst = skip;
        QVERIFY(recorder.start(stationOf(station.url(), u"Test FM"_s), given));
        QTRY_COMPARE_WITH_TIMEOUT(recorder.state(), Recorder::State::Recording, kWait);
        QVERIFY2(recorder.song().isEmpty(), "the title came before the recording began");
        QTRY_COMPARE_WITH_TIMEOUT(recorder.song().title, u"Song A"_s, kWait);
        QTest::qWait(2500);
        recorder.stop();
        QVERIFY(stopped.wait(kWait));
        if (skip) {
            QCOMPARE(finished.count(), 0);
            QVERIFY(QDir(folder.path()).entryList(QDir::Files).isEmpty());
        } else {
            QCOMPARE(finished.count(), 1);
            const auto info = finished.first().first().value<RecordingInfo>();
            QCOMPARE(info.path, folder.filePath(u"Artist A - Song A (incomplete).mp3"_s));
            QVERIFY(!info.complete);
        }
    }

    void quittingWhileRecordingLeavesOneProperFile()
    {
        FakeStation station;
        station.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 4000);
        station.setTitle("Artist A - Song A");
        QVERIFY(station.listen());
        QTemporaryDir folder;
        QStringList files;
        {
            Recorder recorder;
            QSignalSpy finished(&recorder, &Recorder::recordingFinished);
            RecordingOptions keep = options(folder.path());
            keep.skipIncompleteFirst = false;
            QVERIFY(recorder.start(stationOf(station.url(), u"Test FM"_s), keep));
            QTRY_COMPARE_WITH_TIMEOUT(recorder.state(), Recorder::State::Recording, kWait);
            QTest::qWait(2000);
            // As the app quits: stop, wait here a bounded time, and go.
            QElapsedTimer clock;
            clock.start();
            QVERIFY(recorder.stopAndWait(5000));
            QVERIFY2(clock.elapsed() < 5000, qPrintable(QString::number(clock.elapsed())));
            QCOMPARE(finished.count(), 1);
        }
        files = QDir(folder.path()).entryList(QDir::Files | QDir::Hidden);
        // The song's own file, and no half-written file left behind.
        QCOMPARE(files, QStringList{u"Artist A - Song A (incomplete).mp3"_s});
        if (m_probe) {
            QVERIFY(probe(folder.filePath(files.first())).ok);
        }
    }

    void quittingWhileASongWaitsForItsCover()
    {
        // A cover server that takes the question and never answers.
        QTcpServer silent;
        QList<QTcpSocket*> held;
        connect(&silent, &QTcpServer::newConnection, this, [&silent, &held] {
            while (QTcpSocket* socket = silent.nextPendingConnection()) {
                held << socket;
            }
        });
        QVERIFY(silent.listen(QHostAddress::LocalHost));
        const QUrl hanging(u"http://127.0.0.1:%1"_s.arg(silent.serverPort()));
        SongArtwork artwork;
        artwork.setServers(hanging, hanging);

        FakeStation station;
        station.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 4000);
        station.setTitle("Artist A - Song A");
        QVERIFY(station.listen());
        QTemporaryDir folder;
        Recorder recorder;
        recorder.setArtwork(&artwork);
        QSignalSpy finished(&recorder, &Recorder::recordingFinished);
        QVERIFY(recorder.start(stationOf(station.url(), u"Test FM"_s), options(folder.path())));
        QTRY_COMPARE_WITH_TIMEOUT(recorder.state(), Recorder::State::Recording, kWait);
        station.setTitle("Artist B - Song B");
        QTRY_COMPARE_WITH_TIMEOUT(recorder.song().artist, u"Artist B"_s, kWait);
        QTest::qWait(3000);
        station.setTitle("Artist C - Song C");
        // Song B's file is done and waits for its cover.
        QTRY_VERIFY_WITH_TIMEOUT(QDir(folder.path()).exists(u"Artist B - Song B.mp3"_s), kWait);
        QTest::qWait(300);
        QCOMPARE(finished.count(), 0);

        QElapsedTimer clock;
        clock.start();
        QVERIFY(recorder.stopAndWait(5000));
        QVERIFY2(clock.elapsed() < 3000, qPrintable(QString::number(clock.elapsed())));
        // Tagged without the cover and handed over, for Recordings to list.
        QVERIFY(std::ranges::any_of(finished, [](const QList<QVariant>& args) {
            return args.first().value<RecordingInfo>().title == u"Song B";
        }));
        qDeleteAll(held);
    }

    void wholeRecording()
    {
        FakeStation station;
        station.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 4000);
        station.setTitle("Artist A - Song A");
        QVERIFY(station.listen());
        QTemporaryDir folder;
        Recorder recorder;
        QSignalSpy finished(&recorder, &Recorder::recordingFinished);
        QSignalSpy stopped(&recorder, &Recorder::stopped);
        RecordingOptions whole = options(folder.path());
        whole.perSong = false;
        QVERIFY(recorder.start(stationOf(station.url(), u"Test FM"_s), whole));
        QTRY_COMPARE_WITH_TIMEOUT(recorder.state(), Recorder::State::Recording, kWait);
        station.setTitle("Artist B - Song B");
        QTest::qWait(4000);
        recorder.stop();
        QVERIFY(stopped.wait(kWait));
        QCOMPARE(finished.count(), 1);
        const auto info = finished.first().first().value<RecordingInfo>();
        QVERIFY(info.whole);
        QVERIFY(info.complete);
        QVERIFY2(QFileInfo(info.path).fileName().startsWith(u"Test FM "_s), qPrintable(info.path));
        QVERIFY(info.path.endsWith(u".mp3"_s));
        if (m_probe) {
            const Probe probed = probe(info.path);
            QVERIFY(probed.ok);
            // The burst the server sent at the start is in the file too.
            QVERIFY2(probed.seconds > 3.0, qPrintable(QString::number(probed.seconds)));
        }

        RecordingsIndex index(folder.filePath(u"recordings.json"_s));
        index.add(info);
        RecordingsIndex reloaded(folder.filePath(u"recordings.json"_s));
        QCOMPARE(reloaded.recordings().size(), 1);
        QCOMPARE(reloaded.recordings().first(), info);
        QVERIFY(reloaded.remove(info.path, true));
        QVERIFY(!QFileInfo::exists(info.path));
        QVERIFY(reloaded.recordings().isEmpty());
    }

    void recordsOneStationWhileAnotherPlays()
    {
        FakeStation recorded;
        recorded.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 4000);
        recorded.setTitle("Shreya Nair - Saawan Aaya");
        QVERIFY(recorded.listen());
        FakeStation played;
        played.setAudio(playerTestFile(u"tone-3k.mp3"_s), "audio/mpeg", 4000);
        played.setTitle("Camille Darcy Trio - Blue Hour in Lyon");
        QVERIFY(played.listen());

        Player player;
        player.setAudioOutput(u"null"_s);
        QVERIFY(player.isAvailable());
        player.play(stationOf(played.url(), u"Jazz Cellar"_s));

        QTemporaryDir folder;
        Recorder recorder;
        QSignalSpy finished(&recorder, &Recorder::recordingFinished);
        QSignalSpy stopped(&recorder, &Recorder::stopped);
        RecordingOptions whole = options(folder.path());
        whole.perSong = false;
        QVERIFY(recorder.start(stationOf(recorded.url(), u"Bollywood Gold"_s), whole));
        QTRY_COMPARE_WITH_TIMEOUT(recorder.state(), Recorder::State::Recording, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), Player::State::Playing, kWait);
        QCOMPARE(recorder.song().title, u"Saawan Aaya"_s);
        QTRY_COMPARE_WITH_TIMEOUT(player.song().title, u"Blue Hour in Lyon"_s, kWait);

        // The listener stops, then plays something else: the recording goes on.
        player.stop();
        QTest::qWait(1000);
        QCOMPARE(recorder.state(), Recorder::State::Recording);
        player.play(stationOf(recorded.url(), u"Bollywood Gold"_s));
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), Player::State::Playing, kWait);
        QCOMPARE(recorder.state(), Recorder::State::Recording);
        QCOMPARE(recorded.listeners(), 2);
        QTest::qWait(1000);

        recorder.stop();
        QVERIFY(stopped.wait(kWait));
        QCOMPARE(finished.count(), 1);
        QCOMPARE(player.state(), Player::State::Playing);
        const auto info = finished.first().first().value<RecordingInfo>();
        QCOMPARE(info.stationName, u"Bollywood Gold"_s);
        if (m_probe) {
            QVERIFY(probe(info.path).ok);
        }
    }

    void stopBeforeTheFirstSound()
    {
        // No file is running yet, so stop() has nothing to wait for; stopped() still comes
        // after it returns, so a caller can connect to it after calling stop().
        FakeStation station;
        station.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 4000);
        station.setSilent(true);
        QVERIFY(station.listen());
        QTemporaryDir folder;
        Recorder recorder;
        QSignalSpy finished(&recorder, &Recorder::recordingFinished);
        QVERIFY(recorder.start(stationOf(station.url(), u"Test FM"_s), options(folder.path())));
        QCOMPARE(recorder.state(), Recorder::State::Connecting);
        recorder.stop();
        QSignalSpy stopped(&recorder, &Recorder::stopped);
        QVERIFY(stopped.wait(kWait));
        QCOMPARE(recorder.state(), Recorder::State::Idle);
        QCOMPARE(finished.count(), 0);
    }

    void refusesWithoutAStation()
    {
        Recorder recorder;
        QSignalSpy failed(&recorder, &Recorder::failed);
        QVERIFY(!recorder.start(Station{}, RecordingOptions{}));
        QCOMPARE(failed.count(), 1);
        QVERIFY(!recorder.isActive());
    }
};

QTEST_GUILESS_MAIN(TestPlayerRecorder)
#include "tst_player_recorder.moc"
