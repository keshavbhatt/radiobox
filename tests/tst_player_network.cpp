#include "services/player/mpv_library.h"
#include "services/player/player.h"
#include "services/player/recorder.h"
#include "services/player/visualizer.h"

#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "player_measure.h"

using namespace Qt::StringLiterals;
using namespace radiobird::services;

namespace {

constexpr int kWait = 30000;

Station stationOf(const QString& id, const QString& name, const QStringList& urls)
{
    Station station;
    station.id = id;
    station.name = name;
    for (const QString& url : urls) {
        station.streams.append(StationStream{.url = QUrl(url), .codec = {}, .bitrateKbps = 0});
    }
    return station;
}

} // namespace

/// Real stations on the internet. Runs only with RADIOBIRD_NETWORK_TESTS=1, so ordinary runs
/// never touch the network. Plays to the null output: nothing is heard.
class TestPlayerNetwork : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        if (qEnvironmentVariableIntValue("RADIOBIRD_NETWORK_TESTS") != 1) {
            QSKIP("set RADIOBIRD_NETWORK_TESTS=1 to play real stations");
        }
        if (MpvLibrary::instance() == nullptr) {
            QSKIP(qPrintable(u"libmpv not found: "_s + MpvLibrary::lastError()));
        }
    }

    void init()
    {
        // Qt's HTTP/2 reading a connection the server closed: a request sent over HTTP/2.
        QTest::failOnWarning(QRegularExpression(u"device not open"_s));
    }

    void plays_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QStringList>("urls");
        QTest::newRow("mp3 icy") << u"SomaFM Groove Salad"_s
                                 << QStringList{u"https://ice1.somafm.com/groovesalad-128-mp3"_s};
        QTest::newRow("pls") << u"SomaFM Drone Zone"_s << QStringList{u"https://somafm.com/dronezone.pls"_s};
        QTest::newRow("aac") << u"Radio Paradise"_s << QStringList{u"https://stream.radioparadise.com/aac-128"_s};
        QTest::newRow("dead first") << u"SomaFM Groove Salad"_s
                                    << QStringList{u"http://127.0.0.1:9/nothing"_s,
                                                   u"https://ice2.somafm.com/groovesalad-128-mp3"_s};
    }

    void plays()
    {
        QFETCH(QString, name);
        QFETCH(QStringList, urls);
        Player player;
        player.setAudioOutput(u"null"_s);
        player.setClientName(u"Radiobird"_s, u"test"_s);
        QSignalSpy first(&player, &Player::firstSound);
        player.play(stationOf(u"net"_s, name, urls));
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), Player::State::Playing, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(player.facts().sampleRateHz > 0, kWait);
        QTRY_VERIFY_WITH_TIMEOUT(!player.song().isEmpty(), kWait);
        qInfo().noquote() << name << "first sound after" << first.first().first().toLongLong() << "ms;"
                          << player.facts().codec << player.facts().bitrateKbps << "kbps"
                          << player.facts().sampleRateHz << "Hz" << player.facts().channels << "ch; song:"
                          << player.song().display() << "; stream" << player.streamIndex();
    }

    void cost()
    {
        Player player;
        player.setAudioOutput(u"null"_s);
        player.play(stationOf(u"net"_s, u"SomaFM Groove Salad"_s, {u"https://ice1.somafm.com/groovesalad-128-mp3"_s}));
        QTRY_COMPARE_WITH_TIMEOUT(player.state(), Player::State::Playing, kWait);
        QTest::qWait(3000);
        const double playing = cpuPercentWhile([] { QTest::qWait(10000); });
        player.visualizer()->setMode(Visualizer::Mode::Bars);
        QTest::qWait(1000);
        const double bars = cpuPercentWhile([] { QTest::qWait(10000); });
        qInfo().nospace() << "CPU of one core, 128 kbps 44.1 kHz stereo mp3: playing " << playing
                          << "%, with bars at 30 fps " << bars << "%";
    }

    void records()
    {
        QTemporaryDir folder;
        Recorder recorder;
        QSignalSpy finished(&recorder, &Recorder::recordingFinished);
        QSignalSpy stopped(&recorder, &Recorder::stopped);
        RecordingOptions options;
        options.folder = folder.path();
        options.perSong = false;
        QVERIFY(recorder.start(stationOf(u"net"_s, u"SomaFM Groove Salad"_s,
                                         {u"https://ice1.somafm.com/groovesalad-128-mp3"_s}),
                               options));
        QTRY_COMPARE_WITH_TIMEOUT(recorder.state(), Recorder::State::Recording, kWait);
        QTest::qWait(8000);
        recorder.stop();
        QVERIFY(stopped.wait(kWait));
        QCOMPARE(finished.count(), 1);
        const auto info = finished.first().first().value<RecordingInfo>();
        qInfo() << "recorded" << info.bytes << "bytes," << info.seconds << "s to" << info.path;
        QVERIFY(info.bytes > 100000);
    }
};

QTEST_GUILESS_MAIN(TestPlayerNetwork)
#include "tst_player_network.moc"
