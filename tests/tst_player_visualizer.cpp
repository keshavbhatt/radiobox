#include "services/player/mpv_library.h"
#include "services/player/player.h"
#include "services/player/visualizer.h"

#include <QSignalSpy>
#include <QTest>

#include "player_fake_station.h"
#include "player_measure.h"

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

int peakColumn(const QList<float>& levels)
{
    return int(std::ranges::max_element(levels) - levels.begin());
}

/// The mean of many frames, so one late frame does not decide.
QList<float> averageLevels(Visualizer* visualizer, int frames)
{
    QList<float> sum(Visualizer::kColumns, 0.0F);
    int seen = 0;
    const QMetaObject::Connection connection =
        QObject::connect(visualizer, &Visualizer::levelsChanged, [&](const QList<float>& levels) {
            for (qsizetype i = 0; i < levels.size() && i < sum.size(); ++i) {
                sum[i] += levels.at(i);
            }
            ++seen;
        });
    (void)QTest::qWaitFor([&seen, frames] { return seen >= frames; }, kWait);
    QObject::disconnect(connection);
    for (float& value : sum) {
        value /= float(std::max(seen, 1));
    }
    return sum;
}

} // namespace

/// The visualizer's numbers for known tones, its graph leaving when it is off, and what it
/// costs. Skipped without libmpv or without mpv's render call.
class TestPlayerVisualizer : public QObject
{
    Q_OBJECT

private:
    std::unique_ptr<FakeStation> m_station;
    std::unique_ptr<Player> m_player;

    void playTone(const QString& file)
    {
        m_station = std::make_unique<FakeStation>();
        m_station->setAudio(playerTestFile(file), "audio/mpeg", 4000);
        QVERIFY(m_station->listen());
        m_player = std::make_unique<Player>();
        m_player->setAudioOutput(u"null"_s);
        m_player->setLoudnessLevelling(false);
        m_player->play(stationOf(m_station->url()));
        QTRY_COMPARE_WITH_TIMEOUT(m_player->state(), Player::State::Playing, kWait);
    }

private Q_SLOTS:
    void initTestCase()
    {
        if (MpvLibrary::instance() == nullptr) {
            QSKIP(qPrintable(u"libmpv not found: "_s + MpvLibrary::lastError()));
        }
        if (!MpvLibrary::instance()->api().hasRender()) {
            QSKIP("this libmpv has no render call");
        }
    }

    void cleanup()
    {
        m_player.reset();
        m_station.reset();
    }

    void graphs()
    {
        QCOMPARE(Visualizer::graph(Visualizer::Mode::Off, 30), QString());
        const QString bars = Visualizer::graph(Visualizer::Mode::Bars, 30);
        QVERIFY(bars.startsWith(u"[aid1]asplit[ao][rbv];[rbv]showfreqs=s=64x64"_s));
        QVERIFY(bars.endsWith(u"fps=30[vo]"_s));
        QVERIFY(Visualizer::graph(Visualizer::Mode::Wave, 60).contains(u"showwaves=s=64x64"_s));
    }

    void barsPeakWhereTheToneIs()
    {
        playTone(u"tone-1k.mp3"_s);
        Visualizer* visualizer = m_player->visualizer();
        QVERIFY(visualizer->isAvailable());
        QSignalSpy failed(visualizer, &Visualizer::failed);
        visualizer->setMode(Visualizer::Mode::Bars);
        QSignalSpy frames(visualizer, &Visualizer::levelsChanged);
        QVERIFY(frames.wait(kWait));
        const QList<float> low = averageLevels(visualizer, 30);
        QCOMPARE(low.size(), Visualizer::kColumns);
        const int lowPeak = peakColumn(low);
        qInfo() << "1 kHz peak column" << lowPeak << "level" << low.at(lowPeak);
        QVERIFY(low.at(lowPeak) > 0.5F);
        // Far from the tone there is next to nothing.
        QVERIFY(low.first() < 0.5F * low.at(lowPeak));
        QVERIFY(low.last() < 0.5F * low.at(lowPeak));

        // Frames come at about the asked rate.
        frames.clear();
        QTest::qWait(2000);
        qInfo() << "frames in 2 s at 30 fps:" << frames.count();
        QVERIFY(frames.count() > 40);

        cleanup();
        playTone(u"tone-3k.mp3"_s);
        m_player->visualizer()->setMode(Visualizer::Mode::Bars);
        const QList<float> high = averageLevels(m_player->visualizer(), 30);
        const int highPeak = peakColumn(high);
        qInfo() << "3 kHz peak column" << highPeak;
        // On a log scale 3 kHz is about 1.6 octaves above 1 kHz: clearly to the right.
        QVERIFY2(highPeak > lowPeak + 4, qPrintable(u"%1 vs %2"_s.arg(highPeak).arg(lowPeak)));
        QVERIFY(failed.isEmpty());
    }

    void waveAndOff()
    {
        playTone(u"tone-1k.mp3"_s);
        Visualizer* visualizer = m_player->visualizer();
        visualizer->setMode(Visualizer::Mode::Wave);
        const QList<float> wave = averageLevels(visualizer, 10);
        QCOMPARE(wave.size(), Visualizer::kColumns);
        QVERIFY(std::ranges::any_of(wave, [](float v) { return v > 0.0F; }));

        visualizer->setMode(Visualizer::Mode::Off);
        QSignalSpy frames(visualizer, &Visualizer::levelsChanged);
        QTest::qWait(1000);
        QVERIFY(frames.count() <= 1);
        QCOMPARE(m_player->state(), Player::State::Playing);
        QTRY_VERIFY_WITH_TIMEOUT(visualizer->levels().isEmpty() ||
                                     std::ranges::all_of(visualizer->levels(), [](float v) { return v == 0.0F; }),
                                 2000);
    }

    void cost()
    {
        playTone(u"tone-1k.mp3"_s);
        QTest::qWait(1500);
        const double without = cpuPercentWhile([] { QTest::qWait(4000); });
        m_player->visualizer()->setMode(Visualizer::Mode::Bars);
        QTest::qWait(1000);
        const double bars = cpuPercentWhile([] { QTest::qWait(4000); });
        m_player->visualizer()->setFrameRate(60);
        QTest::qWait(1000);
        const double bars60 = cpuPercentWhile([] { QTest::qWait(4000); });
        m_player->visualizer()->setMode(Visualizer::Mode::Off);
        QTest::qWait(1000);
        const double off = cpuPercentWhile([] { QTest::qWait(4000); });
        qInfo().nospace() << "CPU of one core, 22 kHz mono test stream: playing " << without << "%, bars at 30 fps "
                          << bars << "%, at 60 fps " << bars60 << "%, after turning it off " << off << "%";
        QCOMPARE(m_player->state(), Player::State::Playing);
    }
};

QTEST_GUILESS_MAIN(TestPlayerVisualizer)
#include "tst_player_visualizer.moc"
