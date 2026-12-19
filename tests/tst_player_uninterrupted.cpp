#include "services/player/equalizer.h"
#include "services/player/mpv_handle.h"
#include "services/player/mpv_library.h"
#include "services/player/player.h"
#include "services/player/recorder.h"
#include "services/player/sleep_timer.h"
#include "services/player/visualizer.h"

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "player_fake_station.h"

using namespace Qt::StringLiterals;
using namespace radiobird::services;

namespace {

constexpr int kWait = 15000;

Station stationOf(const QUrl& url)
{
    Station station;
    station.id = u"tone"_s;
    station.name = u"Tone FM"_s;
    station.streams.append(StationStream{.url = url, .codec = {}, .bitrateKbps = 0});
    return station;
}

} // namespace

/// Nothing the listener does while a station plays may stop, restart or reload its sound:
/// the visualizer's looks and frames, volume, mute, the equalizer, levelling, recording and
/// the sleep timer. Watched on mpv itself: no file end, no restart of playback, the sound's
/// clock moving on steadily, and the player's state staying Playing. Skipped without libmpv.
class TestPlayerUninterrupted : public QObject
{
    Q_OBJECT

private:
    std::unique_ptr<FakeStation> m_station;
    std::unique_ptr<Player> m_player;
    /// Sound clock readings (audio-pts) against the wall clock, in seconds.
    QList<QPair<double, double>> m_clock;
    QElapsedTimer m_wall;
    int m_restarts = 0;
    int m_ends = 0;
    int m_starts = 0;

    void playTone(const QString& file, const QByteArray& type)
    {
        m_station = std::make_unique<FakeStation>();
        m_station->setAudio(playerTestFile(file), type, 4000);
        QVERIFY(m_station->listen());
        m_player = std::make_unique<Player>();
        m_player->setAudioOutput(u"null"_s);
        m_player->play(stationOf(m_station->url()));
        QTRY_COMPARE_WITH_TIMEOUT(m_player->state(), Player::State::Playing, kWait);
        QTest::qWait(1000);
        MpvHandle* mpv = m_player->mpv();
        connect(mpv, &MpvHandle::playbackRestarted, this, [this] { ++m_restarts; });
        connect(mpv, &MpvHandle::fileEnded, this, [this] { ++m_ends; });
        connect(mpv, &MpvHandle::fileStarted, this, [this] { ++m_starts; });
        m_wall.start();
        connect(mpv, &MpvHandle::propertyChanged, this, [this](const QString& name, const QVariant& value) {
            if (name == u"audio-pts" && value.isValid()) {
                m_clock.append({double(m_wall.elapsed()) / 1000.0, value.toDouble()});
            }
        });
        mpv->observe("audio-pts");
    }

    /// The sound's clock only went forward, by about the time that passed, without a gap.
    void checkClock()
    {
        // Readings come with mpv's ticks, fewer while nobody takes its pictures.
        QVERIFY2(m_clock.size() > 8, qPrintable(QString::number(m_clock.size())));
        double worst = 0;
        for (qsizetype i = 1; i < m_clock.size(); ++i) {
            const double wall = m_clock.at(i).first - m_clock.at(i - 1).first;
            const double sound = m_clock.at(i).second - m_clock.at(i - 1).second;
            QVERIFY2(sound >= 0, qPrintable(u"the sound went back by %1 s"_s.arg(-sound)));
            worst = std::max(worst, std::abs(sound - wall));
        }
        const double soundSpan = m_clock.last().second - m_clock.first().second;
        const double wallSpan = m_clock.last().first - m_clock.first().first;
        qInfo().nospace() << m_clock.size() << " clock readings; sound moved " << soundSpan << " s in " << wallSpan
                          << " s; the largest step off the wall clock " << worst << " s";
        // Readings come when the event loop is free, so a busy moment can bunch them a little.
        // A rebuilt filter chain skips about a third of a second; a reload, more.
        QVERIFY2(worst < 0.1, qPrintable(QString::number(worst)));
        QVERIFY2(std::abs(soundSpan - wallSpan) < 0.1, qPrintable(u"%1 vs %2"_s.arg(soundSpan).arg(wallSpan)));
    }

    /// What the player sends to the sound card over `ms` of a station sending `file`, through
    /// mpv's file output, with or without the visualizer's graph (read as the bars read it).
    static QByteArray soundOf(const QString& file, const QByteArray& type, int bytesPerSecond, bool graph, int ms)
    {
        FakeStation station;
        station.setAudio(playerTestFile(file), type, bytesPerSecond);
        if (!station.listen()) {
            return {};
        }
        QTemporaryDir dir;
        const QString path = dir.filePath(u"sound.pcm"_s);
        {
            Player player;
            player.setAudioOutput(u"pcm"_s);
            player.setLoudnessLevelling(false);
            player.setVisualizerGraph(graph);
            if (!player.isAvailable()) {
                return {};
            }
            player.mpv()->setProperty("ao-pcm-file", path);
            player.play(stationOf(station.url()));
            if (!QTest::qWaitFor([&player] { return player.state() == Player::State::Playing; }, kWait)) {
                return {};
            }
            if (graph) {
                player.visualizer()->setMode(Visualizer::Mode::Bars);
            }
            QTest::qWait(ms);
        }
        QFile written(path);
        return written.open(QIODevice::ReadOnly) ? written.readAll() : QByteArray();
    }

    void checkUntouched(const QSignalSpy& states)
    {
        QCOMPARE(m_restarts, 0);
        QCOMPARE(m_ends, 0);
        QCOMPARE(m_starts, 0);
        QCOMPARE(states.count(), 0);
        QCOMPARE(m_player->state(), Player::State::Playing);
        QCOMPARE(m_station->connections(), 1);
        checkClock();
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
        m_clock.clear();
        m_restarts = 0;
        m_ends = 0;
        m_starts = 0;
    }

    void cleanup()
    {
        m_player.reset();
        m_station.reset();
    }

    void soundIsTheSameWithTheGraph_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<QByteArray>("type");
        QTest::addColumn<int>("bytesPerSecond");
        QTest::newRow("mp3 44.1 kHz stereo") << u"tone-2k-44k-stereo.mp3"_s << QByteArray("audio/mpeg") << 16000;
        QTest::newRow("mp3 22 kHz mono") << u"tone-1k.mp3"_s << QByteArray("audio/mpeg") << 4000;
        QTest::newRow("aac 22 kHz mono") << u"tone-1k.aac"_s << QByteArray("audio/aac") << 4000;
    }

    void soundIsTheSameWithTheGraph()
    {
        // The visualizer's graph splits the sound before it is played: what is played must be
        // the same to the sample with it and without it, from the first sample on.
        QFETCH(QString, file);
        QFETCH(QByteArray, type);
        QFETCH(int, bytesPerSecond);
        const QByteArray without = soundOf(file, type, bytesPerSecond, false, 3000);
        const QByteArray with = soundOf(file, type, bytesPerSecond, true, 3000);
        qInfo() << "bytes played without the graph" << without.size() << "with it" << with.size();
        // A second of sound at the least, whatever the rate.
        QVERIFY2(without.size() > 40000 && with.size() > 40000, "too little sound was played");
        const qsizetype both = std::min(without.size(), with.size());
        qsizetype first = 0;
        while (first < both && without.at(first) == with.at(first)) {
            ++first;
        }
        QVERIFY2(first == both, qPrintable(u"the sound differs from byte %1 of %2"_s.arg(first).arg(both)));
    }

    void visualizerLooksAndFrames_data()
    {
        QTest::addColumn<QString>("file");
        QTest::addColumn<QByteArray>("type");
        QTest::newRow("mp3") << u"tone-1k.mp3"_s << QByteArray("audio/mpeg");
        QTest::newRow("aac") << u"tone-1k.aac"_s << QByteArray("audio/aac");
    }

    void visualizerLooksAndFrames()
    {
        QFETCH(QString, file);
        QFETCH(QByteArray, type);
        playTone(file, type);
        QVERIFY(m_player->hasVisualizerGraph());
        QSignalSpy states(m_player.get(), &Player::stateChanged);
        Visualizer* visualizer = m_player->visualizer();
        QSignalSpy frames(visualizer, &Visualizer::levelsChanged);
        const std::array modes{Visualizer::Mode::Bars, Visualizer::Mode::Wave, Visualizer::Mode::Off};
        for (int round = 0; round < 20; ++round) {
            visualizer->setMode(modes.at(static_cast<size_t>(round % 3)));
            QTest::qWait(150);
        }
        visualizer->setMode(Visualizer::Mode::Bars);
        QTest::qWait(500);
        visualizer->setMode(Visualizer::Mode::Off);
        QTest::qWait(500);
        QVERIFY(frames.count() > 10);
        checkUntouched(states);
    }

    void everythingElseAtHand_data()
    {
        QTest::addColumn<QString>("action");
        for (const char* action : {"volume", "mute", "equalizer on", "bands", "equalizer off", "levelling off",
                                   "levelling on", "station volume", "sleep timer", "recording"}) {
            QTest::newRow(action) << QString::fromLatin1(action);
        }
    }

    void everythingElseAtHand()
    {
        QFETCH(QString, action);
        playTone(u"tone-1k.mp3"_s, "audio/mpeg");
        QSignalSpy states(m_player.get(), &Player::stateChanged);
        QSignalSpy commands(m_player->mpv(), &MpvHandle::commandFinished);
        Equalizer* equalizer = m_player->equalizer();
        QTest::qWait(500);
        if (action == u"volume") {
            for (int volume : {30, 60, 10, 45}) {
                m_player->setVolume(volume);
                QTest::qWait(100);
            }
        } else if (action == u"mute") {
            m_player->setMuted(true);
            QTest::qWait(300);
            m_player->setMuted(false);
        } else if (action == u"equalizer on") {
            equalizer->setEnabled(true);
        } else if (action == u"bands") {
            equalizer->setEnabled(true);
            QTest::qWait(1000);
            m_clock.clear();
            m_wall.restart();
            for (int band = 0; band < Equalizer::kBandCount; ++band) {
                equalizer->setGain(band, band % 2 == 0 ? 4.0 : -3.0);
                QTest::qWait(30);
            }
        } else if (action == u"equalizer off") {
            equalizer->setEnabled(true);
            QTest::qWait(1000);
            m_clock.clear();
            m_wall.restart();
            equalizer->setEnabled(false);
        } else if (action == u"levelling off") {
            m_player->setLoudnessLevelling(false);
        } else if (action == u"levelling on") {
            m_player->setLoudnessLevelling(false);
            QTest::qWait(1000);
            m_clock.clear();
            m_wall.restart();
            m_player->setLoudnessLevelling(true);
        } else if (action == u"station volume") {
            m_player->setStationVolumeOffset(-4.0);
        } else if (action == u"sleep timer") {
            SleepTimer sleep;
            sleep.attach(m_player.get());
            sleep.start(30);
            QTest::qWait(200);
            sleep.cancel();
        } else if (action == u"recording") {
            QTemporaryDir folder;
            Recorder recorder;
            QVERIFY(recorder.start(stationOf(m_station->url()), RecordingOptions{.folder = folder.path()}));
            QTest::qWait(1500);
            recorder.stop();
            QTest::qWait(500);
            // The recording has its own connection.
            QTRY_COMPARE_WITH_TIMEOUT(m_station->listeners(), 1, 5000);
        }
        QTest::qWait(1500);
        QCOMPARE(m_restarts, 0);
        QCOMPARE(m_ends, 0);
        QCOMPARE(m_starts, 0);
        QCOMPARE(states.count(), 0);
        QCOMPARE(m_player->state(), Player::State::Playing);
        // Every command to the filters was taken.
        for (const QList<QVariant>& finished : std::as_const(commands)) {
            QCOMPARE(finished.at(1).toInt(), 0);
        }
        checkClock();
    }

    void silenceIsNeverShownAsPlaying()
    {
        // Whatever takes the sound away under a playing stream, the state follows and the
        // player gets it back.
        playTone(u"tone-1k.mp3"_s, "audio/mpeg");
        QSignalSpy states(m_player.get(), &Player::stateChanged);
        // What the old visualizer did on Off: mpv is left with no sound track.
        m_player->mpv()->setProperty("lavfi-complex", QString());
        QTRY_VERIFY_WITH_TIMEOUT(!states.isEmpty(), 5000);
        QVERIFY(m_player->state() != Player::State::Playing);
        QTRY_COMPARE_WITH_TIMEOUT(m_player->state(), Player::State::Playing, kWait);
    }
};

QTEST_GUILESS_MAIN(TestPlayerUninterrupted)
#include "tst_player_uninterrupted.moc"
