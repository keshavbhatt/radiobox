#include "ui/model/fake_player_tools.h"

#include "tk/ui/style.h"
#include "ui/model/fake_data.h"
#include "ui/player/player_text.h"

#include <QCoreApplication>
#include <QMap>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

using namespace Qt::StringLiterals;

namespace radiobox::ui::model {

namespace {

constexpr int kSecondsInMinute = 60;
constexpr int kFrameMs = 33;
constexpr int kColumns = 64;
/// As many as the real spectrum has.
constexpr int kSpectrumColumns = 512;
constexpr int kSlowKbps = 64;

const QMap<QString, std::array<int, kBandCount>>& presetGains()
{
    static const QMap<QString, std::array<int, kBandCount>> kGains{
        {u"Flat"_s, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},          {u"Bass boost"_s, {6, 5, 4, 2, 0, 0, 0, 0, 0, 0}},
        {u"Treble boost"_s, {0, 0, 0, 0, 0, 1, 2, 4, 5, 6}},  {u"Vocal"_s, {-2, -1, 0, 2, 4, 4, 3, 1, 0, -1}},
        {u"Rock"_s, {5, 4, 2, -1, -2, -1, 2, 3, 4, 4}},       {u"Jazz"_s, {3, 4, 2, 0, -1, 0, 1, 2, 3, 2}},
        {u"Classical"_s, {4, 3, 2, 1, 0, 0, 0, 1, 2, 3}},     {u"Pop"_s, {-1, 0, 2, 4, 4, 2, 0, -1, -1, -1}},
        {u"Electronic"_s, {5, 4, 1, 0, -2, 1, 0, 2, 4, 5}},
    };
    return kGains;
}

struct FakeStream
{
    QString codec;
    int kbps;
};

} // namespace

FakePlayerTools::FakePlayerTools(FakePlayer& player, QObject* parent)
    : PlayerTools(parent)
    , m_player(player)
{
    m_eq.presets = {u"Flat"_s, u"Bass boost"_s, u"Treble boost"_s, u"Vocal"_s, u"Rock"_s,
                    u"Jazz"_s, u"Classical"_s, u"Pop"_s, u"Electronic"_s};
    m_eq.on = player.state().equalizerOn;
    m_eq.preset = u"Jazz"_s;
    m_eq.bands = presetGains().value(m_eq.preset);
    m_alarm.station = FakeData::station(u"sunr"_s);
    m_sleepTick.setInterval(std::chrono::seconds(1));
    connect(&m_sleepTick, &QTimer::timeout, this, [this] {
        if (m_sleepLeft > 0) {
            setSleepSecondsLeft(m_sleepLeft - 1);
        } else {
            stopSleep();
            m_player.stop();
        }
    });
    m_frameTick.setInterval(kFrameMs);
    connect(&m_frameTick, &QTimer::timeout, this, &FakePlayerTools::frame);
    connect(&m_player, &Player::stateChanged, this, [this] {
        // A state set from outside (a picture's) names the timer and the equalizer itself.
        const PlayingState s = m_player.state();
        if (s.equalizerOn != m_eq.on) {
            m_eq.on = s.equalizerOn;
            Q_EMIT equalizerChanged();
        }
        if (s.sleepSecondsLeft != m_sleepLeft) {
            m_sleepLeft = s.sleepSecondsLeft;
            Q_EMIT sleepChanged();
        }
        Q_EMIT factsChanged();
    });
}

FakePlayerTools::~FakePlayerTools() = default;

void FakePlayerTools::showInBar()
{
    PlayingState s = m_player.state();
    if (s.equalizerOn == m_eq.on && s.sleepSecondsLeft == m_sleepLeft) {
        return;
    }
    s.equalizerOn = m_eq.on;
    s.sleepSecondsLeft = m_sleepLeft;
    m_player.setState(s);
}

void FakePlayerTools::setEqualizerOn(bool on)
{
    if (on == m_eq.on) {
        return;
    }
    m_eq.on = on;
    showInBar();
    Q_EMIT equalizerChanged();
}

void FakePlayerTools::setBand(int band, int db)
{
    if (band < 0 || band >= kBandCount) {
        return;
    }
    m_eq.bands.at(static_cast<size_t>(band)) = std::clamp(db, kBandMinDb, kBandMaxDb);
    m_eq.preset.clear();
    Q_EMIT equalizerChanged();
}

void FakePlayerTools::applyPreset(const QString& name)
{
    if (!presetGains().contains(name)) {
        return;
    }
    m_eq.preset = name;
    m_eq.bands = presetGains().value(name);
    Q_EMIT equalizerChanged();
}

void FakePlayerTools::resetEqualizer()
{
    applyPreset(u"Flat"_s);
}

void FakePlayerTools::setSameLoudness(bool on)
{
    m_eq.sameLoudness = on;
    Q_EMIT equalizerChanged();
}

void FakePlayerTools::startSleep(int minutes)
{
    m_sleepMinutes = minutes;
    setSleepSecondsLeft(minutes * kSecondsInMinute);
    // Pictures (animations off) hold the time still, as the mocks draw it.
    if (tk::ui::duration(1000) > 0) {
        m_sleepTick.start();
    }
}

void FakePlayerTools::stopSleep()
{
    m_sleepTick.stop();
    setSleepSecondsLeft(-1);
}

void FakePlayerTools::setSleepSecondsLeft(int seconds)
{
    m_sleepLeft = seconds;
    showInBar();
    Q_EMIT sleepChanged();
}

void FakePlayerTools::setAlarm(const AlarmState& alarm)
{
    m_alarm = alarm;
    Q_EMIT alarmChanged();
}

QDateTime FakePlayerTools::nextAlarm() const
{
    return player::nextRing(m_alarm, QDateTime::currentDateTime());
}

StationFacts FakePlayerTools::facts() const
{
    const Station station = m_player.state().station;
    StationFacts facts;
    if (station.id == FakeData::station(u"jazz"_s).id) {
        facts.place = u"Lyon, France"_s;
        facts.language = u"French"_s;
        facts.styles = u"Jazz, bebop, vocal jazz"_s;
        const std::array<FakeStream, 3> streams{FakeStream{.codec = u"AAC"_s, .kbps = 192},
                                                FakeStream{.codec = u"MP3"_s, .kbps = 128},
                                                FakeStream{.codec = u"AAC"_s, .kbps = 48}};
        for (int i = 0; i < 3; ++i) {
            const FakeStream& s = streams.at(static_cast<size_t>(i));
            QString label = u"%1 · %2 kbps"_s.arg(s.codec).arg(s.kbps);
            label += s.kbps <= kSlowKbps ? QCoreApplication::translate("radiobox::ui::player", " · for slow internet")
                     : i == m_stream ? u" · stereo"_s
                                     : QString();
            facts.streams << StreamChoice{.label = label, .current = i == m_stream};
        }
        const FakeStream& now = streams.at(static_cast<size_t>(m_stream));
        facts.stream = u"%1 · %2 kbps · 44.1 kHz stereo"_s.arg(now.codec).arg(now.kbps);
        return facts;
    }
    facts.place = station.country;
    facts.styles = station.styles;
    facts.stream = station.format();
    facts.streams << StreamChoice{.label = station.format(), .current = true};
    return facts;
}

void FakePlayerTools::chooseStream(int index)
{
    m_stream = index;
    Q_EMIT factsChanged();
}

void FakePlayerTools::setVisualizerMode(VisualizerMode mode)
{
    if (mode == m_mode) {
        return;
    }
    m_mode = mode;
    Q_EMIT visualizerModeChanged();
    // The new look gets its frame at once, as the real player's next frame would bring it.
    if (m_running && mode != VisualizerMode::Off) {
        frame();
    }
}

void FakePlayerTools::setVisualizerRunning(bool running)
{
    if (running == m_running) {
        return;
    }
    m_running = running;
    if (!running) {
        m_frameTick.stop();
        return;
    }
    frame();
    // Pictures hold still: one frame, the mock's.
    if (tk::ui::duration(kFrameMs) > 0) {
        m_frameTick.start();
    }
}

void FakePlayerTools::frame()
{
    ++m_frames;
    const quint32 seed = m_frameTick.isActive() ? static_cast<quint32>(m_frames) : 0U;
    if (m_mode == VisualizerMode::Ring) {
        Q_EMIT levelsChanged(mirrorLevels(kSpectrumColumns, seed) + waveLevels(kRingWaveColumns, seed),
                             mirrorColours(kSpectrumColumns, seed));
    } else if (m_mode == VisualizerMode::Mirror || m_mode == VisualizerMode::Glow || m_mode == VisualizerMode::Lights ||
               m_mode == VisualizerMode::Fade) {
        Q_EMIT levelsChanged(mirrorLevels(kSpectrumColumns, seed), mirrorColours(kSpectrumColumns, seed));
    } else {
        Q_EMIT levelsChanged(mockLevels(kColumns, seed), {});
    }
}

QList<float> FakePlayerTools::mirrorLevels(int count, quint32 seed)
{
    // As music looks in the constant-Q spectrum, tilted towards the treble: a few notes and
    // their overtones, each a narrow peak, under a gentle slope from the low notes to the high
    // ones, with a floor of small ones between.
    quint32 h = 2166136261U ^ (seed * 2654435761U);
    const auto next = [&h] {
        h = (h ^ (h >> 15U)) * 2246822507U;
        h ^= h >> 13U;
        return static_cast<double>(h % 1000U) / 1000.0;
    };
    QList<float> out(count, 0.0F);
    // Columns per octave, as the real spectrum's eight and a half octaves over its width.
    const double octave = count / 8.55;
    constexpr std::array<double, 4> kNotes{1.4, 2.3, 3.1, 3.75};
    constexpr int kOvertones = 14;
    constexpr double kWidth = 0.018;
    for (const double note : kNotes) {
        const double strength = 0.55 + (0.3 * next());
        for (int k = 1; k <= kOvertones; ++k) {
            const double at = (note + std::log2(k)) * octave;
            const double peak = strength * std::pow(0.9, k - 1) * (0.75 + (0.25 * next()));
            // Wider in the bass, as the transform's window is.
            const double width = kWidth * count * (1.6 - (at / count));
            for (int i = std::max(0, static_cast<int>(at - (4 * width)));
                 i < std::min(count, static_cast<int>(at + (4 * width)) + 1); ++i) {
                const double d = (i - at) / width;
                out[i] = std::max(out.at(i), static_cast<float>(peak * std::exp(-0.5 * d * d)));
            }
        }
    }
    for (int i = 0; i < count; ++i) {
        const double slope = std::exp(-0.5 * i / count);
        out[i] = static_cast<float>((static_cast<double>(out.at(i)) * slope) + (0.08 * slope * next()));
    }
    return out;
}

QList<QRgb> FakePlayerTools::mirrorColours(int count, quint32 seed)
{
    // Mostly both channels alike (white), here and there leaning to the left (gold) or the
    // right (blue), as bright as the column is loud.
    const QList<float> levels = mirrorLevels(count, seed);
    QList<QRgb> out;
    out.reserve(count);
    for (int i = 0; i < count; ++i) {
        const double lean = std::sin(i * 0.045 + seed * 0.3);
        const double loud = std::min(1.0, 0.25 + (1.4 * static_cast<double>(levels.at(i))));
        const double left = loud * std::min(1.0, 1 + (0.45 * lean));
        const double right = loud * std::min(1.0, 1 - (0.45 * lean));
        out << qRgb(static_cast<int>(255 * left), static_cast<int>(255 * (left + right) / 2),
                    static_cast<int>(255 * right));
    }
    return out;
}

QList<float> FakePlayerTools::mockLevels(int count, quint32 seed)
{
    // The mock's own: an arch over the columns, each bar a random share of it.
    quint32 h = 2166136261U ^ (seed * 2654435761U);
    const auto next = [&h] {
        h = (h ^ (h >> 15U)) * 2246822507U;
        h ^= h >> 13U;
        return static_cast<double>(h % 1000U) / 1000.0;
    };
    QList<float> out;
    out.reserve(count);
    constexpr double kLow = 0.08;
    constexpr double kSpan = 0.92;
    constexpr double kFloor = 0.35;
    constexpr double kShape = 0.8;
    for (int i = 0; i < count; ++i) {
        const double env = std::pow(std::sin(std::numbers::pi * (i + 4) / (count + 10)), kShape);
        out << static_cast<float>(kLow + (kSpan * env * (kFloor + ((1 - kFloor) * next()))));
    }
    return out;
}

QList<float> FakePlayerTools::waveLevels(int count, quint32 seed)
{
    // As the mock draws it: two slow swings and some noise about the middle.
    quint32 h = 7U ^ (seed * 2654435761U);
    const auto next = [&h] {
        h = (h ^ (h >> 15U)) * 2246822507U;
        h ^= h >> 13U;
        return static_cast<double>(h % 1000U) / 1000.0;
    };
    QList<float> out;
    out.reserve(count);
    for (int i = 0; i < count; ++i) {
        const double swing = (0.55 * std::sin(i * 0.9) * std::sin((i * 0.21) + 1)) + (0.45 * (next() - 0.5));
        out << static_cast<float>(0.5 + (0.4 * swing));
    }
    return out;
}

} // namespace radiobox::ui::model
