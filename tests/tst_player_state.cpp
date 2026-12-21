#include "services/player/alarm_clock.h"
#include "services/player/equalizer.h"
#include "services/player/mpv_handle.h"
#include "services/player/mpv_library.h"
#include "services/player/player.h"
#include "services/player/sleep_timer.h"

#include <QElapsedTimer>
#include <QSignalSpy>
#include <QStringDecoder>
#include <QTemporaryDir>
#include <QTest>
#include <QThreadPool>

#include "player_fake_station.h"

using namespace Qt::StringLiterals;
using namespace radiobox::services;

namespace {

constexpr int kWait = 15000;

Station stationOf(const QList<QUrl>& urls, const QString& name = u"Jazz Cellar"_s)
{
    Station station;
    station.id = u"st-1"_s;
    station.name = name;
    for (const QUrl& url : urls) {
        station.streams.append(StationStream{.url = url, .codec = {}, .bitrateKbps = 0});
    }
    return station;
}

/// Waits for the player to reach a state; the states it passed through are in `seen`.
bool reaches(Player& player, Player::State state, QList<Player::State>* seen = nullptr, int timeout = kWait)
{
    QList<Player::State> states;
    const QMetaObject::Connection connection =
        QObject::connect(&player, &Player::stateChanged, [&states](Player::State s) { states.append(s); });
    const bool ok = QTest::qWaitFor([&] { return player.state() == state; }, timeout);
    QObject::disconnect(connection);
    if (seen != nullptr) {
        *seen = states;
    }
    return ok;
}

QVariant readProperty(Player& player, const char* name)
{
    QVariant result;
    bool done = false;
    MpvHandle* mpv = player.mpv();
    quint64 id = 0;
    const QMetaObject::Connection connection =
        QObject::connect(mpv, &MpvHandle::propertyRead, [&](quint64 reply, int, const QVariant& value) {
            if (reply == id) {
                result = value;
                done = true;
            }
        });
    id = mpv->readProperty(name);
    (void)QTest::qWaitFor([&done] { return done; }, 5000);
    QObject::disconnect(connection);
    return result;
}

} // namespace

/// The player against a station on this computer: states, titles, facts, dropped streams,
/// the next stream, playlists, volume and the equalizer. Skipped without libmpv.
class TestPlayerState : public QObject
{
    Q_OBJECT

private:
    std::unique_ptr<FakeStation> m_station;
    std::unique_ptr<Player> m_player;

    void makePlayer()
    {
        m_player = std::make_unique<Player>();
        m_player->setAudioOutput(u"null"_s);
        Player::Retry retry;
        retry.delaysMs = {300, 600};
        retry.connectTimeoutMs = 6000;
        retry.stallMs = 800;
        m_player->setRetry(retry);
        QVERIFY(m_player->isAvailable());
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (MpvLibrary::instance() == nullptr) {
            QSKIP(qPrintable(u"libmpv not found: "_s + MpvLibrary::lastError()));
        }
    }

    void init()
    {
        m_station = std::make_unique<FakeStation>();
        m_station->setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 4000);
        QVERIFY(m_station->listen());
        makePlayer();
    }

    void cleanup()
    {
        m_player.reset();
        m_station.reset();
        // The player's mpv ends on a thread of its own. FFmpeg's messages (an HTTP error, an HLS
        // piece not found) go to one mpv at a time, the first made: the next test's must not
        // start before this one has ended (an HLS player takes a moment longer).
        QVERIFY(QThreadPool::globalInstance()->waitForDone(10000));
    }

    void playsWithTitlesAndFacts()
    {
        m_station->setTitle("Camille Darcy Trio - Blue Hour in Lyon");
        QCOMPARE(m_player->state(), Player::State::Idle);
        QSignalSpy first(m_player.get(), &Player::firstSound);
        QSignalSpy checked(m_player.get(), &Player::streamChecked);
        m_player->play(stationOf({m_station->url()}));
        QCOMPARE(m_player->state(), Player::State::Connecting);
        QVERIFY(reaches(*m_player, Player::State::Playing));
        QCOMPARE(first.count(), 1);
        qInfo() << "time to first sound, local station:" << first.first().first().toLongLong() << "ms";
        QCOMPARE(checked.count(), 1);
        QCOMPARE(checked.first().at(2).toBool(), true);

        QTRY_COMPARE_WITH_TIMEOUT(m_player->song().title, u"Blue Hour in Lyon"_s, kWait);
        QCOMPARE(m_player->song().artist, u"Camille Darcy Trio"_s);
        QTRY_COMPARE_WITH_TIMEOUT(m_player->facts().codec, u"MP3"_s, kWait);
        QTRY_COMPARE_WITH_TIMEOUT(m_player->facts().sampleRateHz, 22050, kWait);
        QCOMPARE(m_player->facts().channels, 1);
        QTRY_COMPARE_WITH_TIMEOUT(m_player->facts().bitrateKbps, 32, kWait);
        QCOMPARE(m_player->streamName(), u"Test FM"_s);

        // A title in Latin-1 and the next song.
        QSignalSpy songs(m_player.get(), &Player::songChanged);
        m_station->setTitle("Beyonc\xE9 - D\xE9j\xE0 Vu");
        QTRY_COMPARE_WITH_TIMEOUT(m_player->song().artist, u"Beyonc\u00E9"_s, kWait);
        QCOMPARE(m_player->song().title, u"D\u00E9j\u00E0 Vu"_s);

        // Windows-1251 from a Russian station, Shift-JIS from a Japanese one.
        m_station->setTitle("\xCA\xE8\xED\xEE - \xC3\xF0\xF3\xEF\xEF\xE0 \xEA\xF0\xEE\xE2\xE8");
        QTRY_COMPARE_WITH_TIMEOUT(m_player->song().artist, u"\u041A\u0438\u043D\u043E"_s, kWait);
        QCOMPARE(m_player->song().title, u"\u0413\u0440\u0443\u043F\u043F\u0430 \u043A\u0440\u043E\u0432\u0438"_s);
        if (QStringDecoder("Shift_JIS").isValid()) {
            m_station->setTitle("\x89\x46\x91\xBD\x93\x63\x83\x71\x83\x4A\x83\x8B - \x83\x74\x83\x40\x81\x5B\x83\x58\x83\x67"
                                "\x83\x89\x83\x75");
            QTRY_COMPARE_WITH_TIMEOUT(m_player->song().artist, u"\u5B87\u591A\u7530\u30D2\u30AB\u30EB"_s, kWait);
        }
        // A title as long as a stream can send (255 blocks of 16 bytes) arrives whole.
        const QByteArray longTitle = "Long Artist - " + QByteArray(4000, 'a');
        m_station->setTitle(longTitle);
        QTRY_COMPARE_WITH_TIMEOUT(m_player->song().title.size(), 4000, kWait);
        QCOMPARE(m_player->state(), Player::State::Playing);

        // The station's own name is no song: the bar shows "no title".
        m_station->setTitle("Jazz Cellar");
        QTRY_VERIFY_WITH_TIMEOUT(m_player->song().isEmpty(), kWait);
        QCOMPARE(m_player->state(), Player::State::Playing);

        m_player->stop();
        QCOMPARE(m_player->state(), Player::State::Stopped);
        QVERIFY(m_player->song().isEmpty());
        QTRY_COMPARE_WITH_TIMEOUT(m_station->listeners(), 0, kWait);
    }

    void reconnectsWhenTheStreamDrops()
    {
        m_player->play(stationOf({m_station->url()}));
        QVERIFY(reaches(*m_player, Player::State::Playing));
        m_station->setRefusing(true);
        m_station->dropAll();
        QList<Player::State> seen;
        QVERIFY(reaches(*m_player, Player::State::Reconnecting, &seen));
        m_station->setRefusing(false);
        QVERIFY(reaches(*m_player, Player::State::Playing, &seen, 30000));
        QVERIFY(m_station->connections() >= 2);
        QCOMPARE(m_player->streamIndex(), 0);
    }

    void anAdvertBreakChangesTheSound()
    {
        m_player->play(stationOf({m_station->url()}));
        QVERIFY(reaches(*m_player, Player::State::Playing));
        QTRY_COMPARE_WITH_TIMEOUT(m_player->facts().sampleRateHz, 22050, kWait);
        QSignalSpy states(m_player.get(), &Player::stateChanged);
        // The advert is in stereo at another rate, sent in the same connection.
        m_station->setAudio(playerTestFile(u"tone-2k-44k-stereo.mp3"_s), "audio/mpeg", 16000);
        QTRY_COMPARE_WITH_TIMEOUT(m_player->facts().sampleRateHz, 44100, kWait);
        QCOMPARE(m_player->facts().channels, 2);
        QCOMPARE(m_player->state(), Player::State::Playing);
        QCOMPARE(states.count(), 0);
        QCOMPARE(m_station->connections(), 1);
        // Then another codec altogether: the player may reconnect, and plays it.
        m_station->setAudio(playerTestFile(u"tone-1k.aac"_s), "audio/aac", 4200);
        QTRY_COMPARE_WITH_TIMEOUT(m_player->facts().codec, u"AAC"_s, 30000);
        QVERIFY(reaches(*m_player, Player::State::Playing, nullptr, 30000));
        qInfo() << "codec change: states" << states.count() << "connections" << m_station->connections();
    }

    void aStationThatStaysDownGivesUp()
    {
        m_player->play(stationOf({m_station->url()}));
        QVERIFY(reaches(*m_player, Player::State::Playing));
        m_station->setRefusing(true);
        QElapsedTimer clock;
        clock.start();
        m_station->dropAll();
        QVERIFY(reaches(*m_player, Player::State::Reconnecting));
        QVERIFY(reaches(*m_player, Player::State::NotAnswering, nullptr, 60000));
        // A try after each pause (here 0.3 and 0.6 s), then it says so, and tries no more.
        qInfo() << "gave up after" << clock.elapsed() << "ms," << m_station->connections() << "connections";
        QVERIFY2(clock.elapsed() < 30000, qPrintable(QString::number(clock.elapsed())));
        QCOMPARE(m_player->failure(), Player::Failure::NoAnswer);
        const int tried = m_station->connections();
        QTest::qWait(5000);
        QCOMPARE(m_station->connections(), tried);
    }

    void movesToTheNextStream()
    {
        FakeStation dead;
        dead.setRefusing(true);
        QVERIFY(dead.listen());
        QSignalSpy checked(m_player.get(), &Player::streamChecked);
        QSignalSpy index(m_player.get(), &Player::streamIndexChanged);
        m_player->play(stationOf({dead.url(), m_station->url()}));
        QVERIFY(reaches(*m_player, Player::State::Playing, nullptr, 30000));
        QCOMPARE(m_player->streamIndex(), 1);
        QCOMPARE(m_player->currentUrl(), m_station->url());
        QCOMPARE(checked.count(), 2);
        QCOMPARE(checked.at(0).at(1).toUrl(), dead.url());
        QCOMPARE(checked.at(0).at(2).toBool(), false);
        QCOMPARE(checked.at(1).at(2).toBool(), true);
        QVERIFY(!index.isEmpty());
    }

    void notAnsweringThenRetry()
    {
        FakeStation missing;
        missing.setNotFound(true);
        QVERIFY(missing.listen());
        m_station->setRefusing(true);
        QSignalSpy notAnswering(m_player.get(), &Player::stationNotAnswering);
        m_player->play(stationOf({m_station->url(), missing.url()}));
        QVERIFY(reaches(*m_player, Player::State::NotAnswering, nullptr, 30000));
        QCOMPARE(notAnswering.count(), 1);
        QCOMPARE(notAnswering.first().first().toString(), u"st-1"_s);

        m_station->setRefusing(false);
        m_player->retry();
        QCOMPARE(m_player->state(), Player::State::Connecting);
        QVERIFY(reaches(*m_player, Player::State::Playing));
        QCOMPARE(m_player->streamIndex(), 0);
    }

    void silentStationTimesOut()
    {
        m_station->setSilent(true);
        Player::Retry retry;
        retry.delaysMs = {200};
        retry.connectTimeoutMs = 2000;
        m_player->setRetry(retry);
        QElapsedTimer clock;
        clock.start();
        m_player->play(stationOf({m_station->url()}));
        QVERIFY(reaches(*m_player, Player::State::NotAnswering, nullptr, 20000));
        // A station that never sent sound is not waited for twice.
        QCOMPARE(m_station->requests(), 1);
        QVERIFY2(clock.elapsed() < 2 * retry.connectTimeoutMs, qPrintable(QString::number(clock.elapsed())));
        QCOMPARE(m_player->failure(), Player::Failure::NoAnswer);
    }

    void hlsPlays_data()
    {
        QTest::addColumn<QString>("path");
        QTest::newRow("a master by its name") << u"/hls/master.m3u8"_s;
        QTest::newRow("a media list by its name") << u"/hls/a.m3u8"_s;
        QTest::newRow("a master under another name") << u"/live"_s;
        // Its pieces named from where it moved to: read once, they are not found; read again.
        QTest::newRow("a media list that moved") << u"/moved/a.m3u8"_s;
    }

    void hlsPlays()
    {
        QFETCH(QString, path);
        const QByteArray piece = playerTestFile(u"tone-1k.aac"_s);
        QByteArray media = "#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:3\n#EXT-X-MEDIA-SEQUENCE:0\n";
        for (int i = 0; i < 4; ++i) {
            const QString name = u"seg%1.aac"_s.arg(i);
            m_station->servePlaylist(u"/hls/"_s + name, piece, "audio/aac");
            media += "#EXTINF:2.0,\n" + name.toUtf8() + "\n";
        }
        m_station->servePlaylist(u"/hls/a.m3u8"_s, media, "application/vnd.apple.mpegurl");
        const QByteArray master = "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=64000,CODECS=\"mp4a.40.2\"\n"
                                  "a.m3u8\n";
        m_station->servePlaylist(u"/hls/master.m3u8"_s, master, "application/vnd.apple.mpegurl");
        m_station->servePlaylist(u"/live"_s,
                                 "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=64000\n" + m_station->url(u"/hls/a.m3u8"_s).toString().toUtf8() + "\n",
                                 "application/vnd.apple.mpegurl");
        m_station->servePlaylist(u"/moved/a.m3u8"_s, "/hls/a.m3u8", "redirect");
        for (int i = 0; i < 4; ++i) {
            m_station->servePlaylist(u"/moved/seg%1.aac"_s.arg(i), {}, "gone");
        }
        m_player->play(stationOf({m_station->url(path)}));
        QVERIFY(reaches(*m_player, Player::State::Playing));
        QCOMPARE(m_player->failure(), Player::Failure::None);
    }

    void failuresAreNamed()
    {
        Player::Retry retry;
        retry.delaysMs = {200, 400};
        retry.connectTimeoutMs = 4000;
        m_player->setRetry(retry);
        // The server says no: one request, no second try, and said so.
        m_station->setStatus(403);
        m_player->play(stationOf({m_station->url()}));
        QVERIFY(reaches(*m_player, Player::State::NotAnswering));
        QCOMPARE(m_player->failure(), Player::Failure::Refused);
        QCOMPARE(m_station->requests(), 1);
        m_station->setStatus(404);
        m_player->play(stationOf({m_station->url()}));
        QVERIFY(reaches(*m_player, Player::State::NotAnswering));
        QCOMPARE(m_player->failure(), Player::Failure::Gone);
        QCOMPARE(m_station->requests(), 2);
        // A web page where the stream should be, and a playlist that lists nothing.
        m_station->setStatus(0);
        m_station->servePlaylist(u"/page"_s, "<!DOCTYPE html><html><body>Listen live</body></html>", "text/html");
        m_station->servePlaylist(u"/tune"_s, "#STATUS: 400\n", "audio/x-mpegurl");
        for (const QString& path : {u"/page"_s, u"/tune"_s}) {
            m_player->play(stationOf({m_station->url(path)}));
            QVERIFY2(reaches(*m_player, Player::State::NotAnswering), qPrintable(path));
            QCOMPARE(m_player->failure(), Player::Failure::NotSound);
        }
        // Streams failing for different reasons: not answering, the plain truth.
        m_station->setStatus(403);
        m_player->play(stationOf({m_station->url(), QUrl(u"http://127.0.0.1:9/nothing"_s)}));
        QVERIFY(reaches(*m_player, Player::State::NotAnswering));
        QCOMPARE(m_player->failure(), Player::Failure::NoAnswer);
        // A newer address learnt while the station gives up is tried at once.
        m_station->setStatus(0);
        m_player->addStream(m_station->url(u"/moved"_s));
        QVERIFY(reaches(*m_player, Player::State::Playing));
        QCOMPARE(m_player->failure(), Player::Failure::None);
    }

    void opensPlaylists()
    {
        const QByteArray stream = m_station->url().toEncoded();
        m_station->servePlaylist(u"/listen.pls"_s, "[playlist]\nFile1=" + stream + "\n", "audio/x-scpls");
        m_station->servePlaylist(u"/listen.asx"_s, "<asx version=\"3.0\"><entry><ref href=\"" + stream + "\"/></entry></asx>",
                                 "video/x-ms-asf");
        m_station->servePlaylist(u"/listen"_s, "#EXTM3U\n" + stream + "\n", "audio/x-mpegurl");
        for (const QString& path : {u"/listen.pls"_s, u"/listen.asx"_s, u"/listen"_s}) {
            m_player->play(stationOf({m_station->url(path)}));
            QVERIFY2(reaches(*m_player, Player::State::Playing), qPrintable(path));
            m_player->stop();
        }
        // Playlists named as such are opened by the player; their streams replace them.
        m_player->play(stationOf({m_station->url(u"/listen.pls"_s)}));
        QVERIFY(reaches(*m_player, Player::State::Playing));
        QCOMPARE(m_player->streams(), QList<QUrl>{m_station->url()});
    }

    // SomaFM's way: the station's own address is refused, and its playlist names that address again
    // before the ones that play. Skipping the repeat must not push the next one past the end of the
    // list (it crashed the app: QList::insert out of range).
    void aPlaylistRepeatingAFailedAddress()
    {
        const QUrl refused = m_station->url(u"/refused"_s);
        m_station->servePlaylist(u"/refused"_s, {}, "gone");
        const QByteArray stream = m_station->url().toEncoded();
        m_station->servePlaylist(u"/soma.pls"_s,
                                 "[playlist]\nNumberOfEntries=4\nFile1=" + refused.toEncoded() + "\nFile2=" + stream
                                     + "\nFile3=" + stream + "\nFile4=" + refused.toEncoded() + "\n",
                                 "audio/x-scpls");
        m_player->play(stationOf({refused, m_station->url(u"/soma.pls"_s)}));
        QVERIFY(reaches(*m_player, Player::State::Playing));
        QCOMPARE(m_player->streams(), (QList<QUrl>{refused, m_station->url()}));
    }

    void addressesThatAreNoStreamAreNeverOpened()
    {
        // A file of this computer as a station's address, then a stream: the stream plays.
        QTemporaryDir dir;
        QFile tone(dir.filePath(u"tone-1k.mp3"_s));
        QVERIFY(tone.open(QIODevice::WriteOnly));
        tone.write(playerTestFile(u"tone-1k.mp3"_s));
        tone.close();
        const QUrl local = QUrl::fromLocalFile(tone.fileName());
        QSignalSpy states(m_player.get(), &Player::stateChanged);
        m_player->play(stationOf({local, QUrl(u"lavfi://sine"_s), m_station->url()}));
        QVERIFY(reaches(*m_player, Player::State::Playing));
        QCOMPARE(m_player->currentUrl(), m_station->url());
        QCOMPARE(readProperty(*m_player, "path").toString(), m_station->url().toString());
        m_player->stop();

        // Only such addresses: the station gives up at once, and nothing was opened.
        m_player->play(stationOf({local}));
        QVERIFY(reaches(*m_player, Player::State::NotAnswering, nullptr, 3000));
        QCOMPARE(m_player->failure(), Player::Failure::NotSound);
        QVERIFY(!readProperty(*m_player, "path").toString().contains(u"tone-1k"_s));

        // An address learnt later is held to the same rule.
        m_player->play(stationOf({m_station->url(u"/gone"_s)}));
        m_station->setNotFound(true);
        QVERIFY(reaches(*m_player, Player::State::NotAnswering));
        m_player->addStream(local);
        QTest::qWait(500);
        QCOMPARE(m_player->state(), Player::State::NotAnswering);
        m_station->setNotFound(false);
    }

    void volumeMuteAndFade()
    {
        QSignalSpy volume(m_player.get(), &Player::volumeChanged);
        QSignalSpy muted(m_player.get(), &Player::mutedChanged);
        m_player->setVolume(40);
        m_player->setVolume(40);
        m_player->setVolume(400);
        QCOMPARE(volume.count(), 2);
        QCOMPARE(m_player->volume(), 100);
        m_player->setVolume(40);
        m_player->setMuted(true);
        QCOMPARE(muted.count(), 1);
        m_player->play(stationOf({m_station->url()}));
        QVERIFY(reaches(*m_player, Player::State::Playing));
        QTRY_COMPARE_WITH_TIMEOUT(readProperty(*m_player, "volume").toDouble(), 40.0, 5000);
        QCOMPARE(readProperty(*m_player, "mute").toBool(), true);
        m_player->setFade(0.5);
        QTRY_COMPARE_WITH_TIMEOUT(readProperty(*m_player, "volume").toDouble(), 20.0, 5000);
        QCOMPARE(m_player->volume(), 40);
        m_player->setStationVolumeOffset(-6.0);
        QTRY_VERIFY_WITH_TIMEOUT(readProperty(*m_player, "volume-gain").toDouble() < -5.0, 5000);
    }

    void equalizerChangesWhilePlaying()
    {
        m_player->setLoudnessLevelling(false);
        m_player->play(stationOf({m_station->url()}));
        QVERIFY(reaches(*m_player, Player::State::Playing));
        // The meter and the equalizer are both there from the start, and stay.
        QCOMPARE(readProperty(*m_player, "af").toList().size(), 2);

        Equalizer* eq = m_player->equalizer();
        QSignalSpy states(m_player.get(), &Player::stateChanged);
        QSignalSpy restarts(m_player->mpv(), &MpvHandle::playbackRestarted);
        eq->applyPreset(u"Rock"_s);
        eq->setEnabled(true);
        QSignalSpy finished(m_player->mpv(), &MpvHandle::commandFinished);
        eq->setGain(5, 6.0);
        QVERIFY(finished.wait(5000));
        QCOMPARE(finished.last().at(1).toInt(), 0);
        eq->applyPreset(u"Jazz"_s);
        m_player->setLoudnessLevelling(true);
        eq->setEnabled(false);
        QTest::qWait(500);
        QCOMPARE(readProperty(*m_player, "af").toList().size(), 2);
        // Every change was a command to the running filters: nothing restarted.
        QVERIFY(states.isEmpty());
        QVERIFY(restarts.isEmpty());
        QCOMPARE(m_player->state(), Player::State::Playing);
    }

    void alarmThatNeverSoundsLeavesTheNextStationLoud_data()
    {
        QTest::addColumn<QString>("how");
        QTest::newRow("not answering") << u"refused"_s;
        QTest::newRow("stopped while connecting") << u"stopped"_s;
        QTest::newRow("no address") << u"invalid"_s;
    }

    void alarmThatNeverSoundsLeavesTheNextStationLoud()
    {
        QFETCH(QString, how);
        Alarm alarm;
        alarm.volume = 50;
        alarm.rampUp = true;
        Station alarmStation = stationOf({m_station->url()}, u"Morning FM"_s);
        alarmStation.id = u"st-alarm"_s;
        if (how == u"refused") {
            m_station->setStatus(403);
        } else if (how == u"invalid") {
            alarmStation.streams.clear();
        }
        AlarmClock::wake(m_player.get(), alarmStation, alarm);
        if (how == u"refused") {
            QVERIFY(reaches(*m_player, Player::State::NotAnswering));
            m_station->setStatus(0);
        } else if (how == u"stopped") {
            m_player->stop();
        }
        // The listener's next station plays at the alarm's volume at once, not from silence.
        m_player->play(stationOf({m_station->url()}));
        QVERIFY(reaches(*m_player, Player::State::Playing));
        QTest::qWait(1500);
        QCOMPARE(m_player->fade(), 1.0);
        QCOMPARE(readProperty(*m_player, "volume").toDouble(), 50.0);
    }

    // A change of station keeps the old station's level while it fades out, and gives the new
    // one its own as it starts: set at once, the old station's last moment came out louder
    // (owner, 2026-12-21: "a sudden volume bump").
    void theOldStationFadesOutAtItsOwnLevel()
    {
        m_player->setVolume(8);
        m_player->setFadeBetweenStations(true);
        m_player->setLoudnessLevelling(false);
        Station quiet = stationOf({m_station->url()});
        quiet.volumeOffsetDb = -6.0;
        m_player->play(quiet);
        QVERIFY(reaches(*m_player, Player::State::Playing));
        QTRY_VERIFY_WITH_TIMEOUT(readProperty(*m_player, "volume-gain").toDouble() < -5.0, 5000);
        Station loud = stationOf({m_station->url(u"/loud"_s)}, u"Loud FM"_s);
        loud.id = u"st-loud"_s;
        loud.volumeOffsetDb = 6.0;
        m_player->play(loud);
        // Fading out: still the old station's level.
        QVERIFY(m_player->fade() > 0.0);
        const double fading = readProperty(*m_player, "volume-gain").toDouble();
        QVERIFY2(fading < -5.0, qPrintable(QString::number(fading)));
        QVERIFY(reaches(*m_player, Player::State::Playing));
        QTRY_VERIFY_WITH_TIMEOUT(readProperty(*m_player, "volume-gain").toDouble() > 5.0, 5000);
    }

    void alarmWhileAnotherStationPlaysStillStartsSlowly()
    {
        m_player->setVolume(60);
        m_player->play(stationOf({m_station->url()}));
        QVERIFY(reaches(*m_player, Player::State::Playing));
        Alarm alarm;
        alarm.volume = 50;
        alarm.rampUp = true;
        Station alarmStation = stationOf({m_station->url(u"/alarm"_s)}, u"Morning FM"_s);
        alarmStation.id = u"st-alarm"_s;
        AlarmClock::wake(m_player.get(), alarmStation, alarm);
        QVERIFY(reaches(*m_player, Player::State::Playing));
        // A second into the minute of getting louder, not the station change's short fade-in.
        QTest::qWait(1000);
        QVERIFY2(m_player->fade() < 0.1, qPrintable(QString::number(m_player->fade())));
        QVERIFY(readProperty(*m_player, "volume").toDouble() < 5.0);
    }

    void stationChangeDuringTheSleepTimersFade()
    {
        m_player->play(stationOf({m_station->url()}));
        QVERIFY(reaches(*m_player, Player::State::Playing));
        // The sleep timer's last minute: its fade moves every quarter second.
        qint64 now = 1'000'000;
        SleepTimer sleep(nullptr, [&now] { return now; });
        sleep.attach(m_player.get());
        sleep.start(1);
        now += 30 * 1000;
        QTimer clock;
        clock.setInterval(50);
        connect(&clock, &QTimer::timeout, this, [&now] { now += 50; });
        clock.start();
        QTest::qWait(300);
        Station other = stationOf({m_station->url(u"/other"_s)}, u"Other FM"_s);
        other.id = u"st-other"_s;
        m_player->play(other);
        QVERIFY(reaches(*m_player, Player::State::Playing, nullptr, 5000));
        QCOMPARE(m_player->station().id, u"st-other"_s);
        sleep.cancel();
    }
};

QTEST_GUILESS_MAIN(TestPlayerState)
#include "tst_player_state.moc"
