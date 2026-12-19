#include "services/player/sound_chain.h"

#include "services/player/mpv_handle.h"
#include "services/player/player_logging.h"

#include <algorithm>

using namespace Qt::StringLiterals;

namespace radiobird::services {

namespace {

// Labels of the filters in mpv's chain, and the instance names of the bands inside the
// equalizer's FFmpeg graph, which commands are addressed to.
constexpr auto kEqLabel = "rbeq";
constexpr auto kMeterLabel = "rbmeter";
constexpr auto kMeterProperty = "af-metadata/rbmeter";

QString bandTarget(int band)
{
    return u"equalizer@rbeq"_s + QString::number(band);
}

QString number(double value)
{
    return QString::number(value, 'f', 1);
}

} // namespace

void LoudnessLeveller::start(double knownLufs)
{
    m_measured = std::nan("");
    m_gain = std::isfinite(knownLufs) ? gainFor(knownLufs) : 0.0;
}

double LoudnessLeveller::gainFor(double lufs)
{
    return std::clamp(kTargetLufs - lufs, kMinGainDb, kMaxGainDb);
}

double LoudnessLeveller::update(double integratedLufs, double elapsed, double dt)
{
    // Below -70 LUFS the meter has heard only silence; until it settles it is not trusted.
    if (!std::isfinite(integratedLufs) || integratedLufs < -70.0 || elapsed < kSettleSeconds) {
        return m_gain;
    }
    m_measured = integratedLufs;
    const double wanted = gainFor(integratedLufs);
    const double step = kStepDbPerSecond * std::max(dt, 0.0);
    m_gain += std::clamp(wanted - m_gain, -step, step);
    return m_gain;
}

SoundChain::SoundChain(MpvHandle* mpv, Equalizer* equalizer, QObject* parent)
    : QObject(parent)
    , m_mpv(mpv)
    , m_equalizer(equalizer)
{
    m_fadeTimer.setInterval(40);
    connect(&m_fadeTimer, &QTimer::timeout, this, [this] {
        const double t = m_fadeMs <= 0 ? 1.0 : std::min(1.0, double(m_fadeClock.elapsed()) / m_fadeMs);
        m_fade = m_fadeFrom + (m_fadeTo - m_fadeFrom) * t;
        applyVolume();
        if (t >= 1.0) {
            m_fadeTimer.stop();
            Q_EMIT fadeFinished(m_fade);
        }
    });

    const auto sendAll = [this] {
        for (int band = 0; band < Equalizer::kBandCount; ++band) {
            sendBand(band, m_equalizer->gain(band));
        }
    };
    connect(m_equalizer, &Equalizer::enabledChanged, this, sendAll);
    connect(m_equalizer, &Equalizer::gainChanged, this, &SoundChain::sendBand);
    connect(m_equalizer, &Equalizer::gainsChanged, this, sendAll);
    connect(m_mpv, &MpvHandle::propertyChanged, this, [this](const QString& name, const QVariant& value) {
        if (name == QLatin1StringView(kMeterProperty) && value.isValid()) {
            measure(value);
        }
    });
    m_mpv->observe(kMeterProperty);
    applyFilters();
    applyVolume();
    applyGain();
}

SoundChain::~SoundChain() = default;

bool SoundChain::bandFits(int band, int sampleRateHz)
{
    // Rates below 16 kHz are not radio; until the rate is known, assume the lowest.
    constexpr int kAssumedRate = 16000;
    const int rate = sampleRateHz > 0 ? sampleRateHz : kAssumedRate;
    // Kept clear of the limit (0.45 rather than 0.5): an octave-wide band right at the edge
    // only distorts.
    return double(Equalizer::kFrequencies.at(static_cast<size_t>(band))) < 0.45 * double(rate);
}

QString SoundChain::filterChain(const Equalizer::Gains& gains, int sampleRateHz)
{
    QStringList bands;
    for (int band = 0; band < Equalizer::kBandCount; ++band) {
        const bool fits = bandFits(band, sampleRateHz);
        const int hz = fits ? Equalizer::kFrequencies.at(static_cast<size_t>(band)) : kParkedHz;
        bands.append(u"equalizer@rbeq"_s + QString::number(band) + u"=f="_s + QString::number(hz) + u":t=o:w=1:g="_s +
                     number(fits ? gains.at(static_cast<size_t>(band)) : 0.0));
    }
    // The meter comes first, so it hears the station and not the listener's equalizer.
    return QLatin1StringView("@") + QLatin1StringView(kMeterLabel) + u":lavfi=[ebur128=metadata=1:peak=none],@"_s +
           QLatin1StringView(kEqLabel) + u":lavfi=["_s + bands.join(u',') + u']';
}

double SoundChain::effectiveGain(int band) const
{
    return m_equalizer->isEnabled() ? m_equalizer->gain(band) : 0.0;
}

Equalizer::Gains SoundChain::effectiveGains() const
{
    Equalizer::Gains gains{};
    for (int band = 0; band < Equalizer::kBandCount; ++band) {
        gains.at(static_cast<size_t>(band)) = effectiveGain(band);
    }
    return gains;
}

void SoundChain::applyFilters()
{
    const QString chain = filterChain(effectiveGains(), m_sampleRate);
    if (chain == m_appliedChain) {
        return;
    }
    m_appliedChain = chain;
    qCDebug(lcSound) << "filters:" << chain;
    m_mpv->setProperty("af", chain);
}

void SoundChain::prepareStream()
{
    m_sampleRate = 0;
    // mpv makes the filters again from this text for each stream, so commands sent since the
    // last one are written into it: always set, even when it reads the same.
    m_appliedChain = filterChain(effectiveGains(), 0);
    m_mpv->setProperty("af", m_appliedChain);
}

void SoundChain::sendBand(int band, double /*db*/)
{
    if (!bandFits(band, m_sampleRate)) {
        // Parked at 0 dB until the rate allows it; it joins with its gain then.
        return;
    }
    m_mpv->command(
        {u"af-command"_s, QString::fromLatin1(kEqLabel), u"g"_s, number(effectiveGain(band)), bandTarget(band)});
}

void SoundChain::setVolume(int volume)
{
    m_volume = std::clamp(volume, 0, 100);
    applyVolume();
}

void SoundChain::setMuted(bool muted)
{
    m_muted = muted;
    m_mpv->setProperty("mute", muted);
}

void SoundChain::applyVolume()
{
    m_mpv->setProperty("volume", double(m_volume) * std::clamp(m_fade, 0.0, 1.0));
}

void SoundChain::setLevelling(bool on)
{
    if (on == m_levelling) {
        return;
    }
    // The meter stays in the chain either way: taking it out would rebuild mpv's filters.
    m_levelling = on;
    if (!on) {
        m_leveller.start();
    }
    applyGain();
}

void SoundChain::setStationOffsetDb(double db)
{
    m_stationOffsetDb = std::isfinite(db) ? db : 0.0;
    applyGain();
}

void SoundChain::applyGain()
{
    const double gain = m_stationOffsetDb + (m_levelling ? m_leveller.gainDb() : 0.0);
    m_mpv->setProperty("volume-gain", gain);
}

void SoundChain::startStation(double knownLufs)
{
    m_leveller.start(m_levelling ? knownLufs : std::nan(""));
    m_sounding.invalidate();
    applyGain();
}

void SoundChain::setSampleRate(int hz)
{
    hz = std::max(hz, 0);
    if (hz == m_sampleRate) {
        return;
    }
    const int before = m_sampleRate;
    m_sampleRate = hz;
    for (int band = 0; band < Equalizer::kBandCount; ++band) {
        const bool fitted = bandFits(band, before);
        const bool fits = bandFits(band, hz);
        if (fits == fitted) {
            continue;
        }
        // To its own frequency first, then its gain; or back to the parking place at 0 dB.
        const QString target = bandTarget(band);
        const int frequency = fits ? Equalizer::kFrequencies.at(static_cast<size_t>(band)) : kParkedHz;
        if (!fits) {
            m_mpv->command({u"af-command"_s, QString::fromLatin1(kEqLabel), u"g"_s, number(0.0), target});
        }
        m_mpv->command(
            {u"af-command"_s, QString::fromLatin1(kEqLabel), u"f"_s, QString::number(frequency), target});
        if (fits) {
            m_mpv->command({u"af-command"_s, QString::fromLatin1(kEqLabel), u"g"_s, number(effectiveGain(band)), target});
        }
    }
}

void SoundChain::setSounding(bool sounding)
{
    if (sounding && !m_sounding.isValid()) {
        m_sounding.start();
        m_lastMeasureMs = 0;
    } else if (!sounding) {
        m_sounding.invalidate();
    }
}

void SoundChain::measure(const QVariant& reading)
{
    if (!m_levelling || !m_sounding.isValid()) {
        return;
    }
    const qint64 now = m_sounding.elapsed();
    // Readings arrive several times a second; a step every quarter second is plenty.
    if (now - m_lastMeasureMs < 250) {
        return;
    }
    const double dt = double(now - m_lastMeasureMs) / 1000.0;
    m_lastMeasureMs = now;
    bool ok = false;
    const double integrated = reading.toMap().value(u"lavfi.r128.I"_s).toString().toDouble(&ok);
    if (!ok) {
        return;
    }
    const double before = m_leveller.gainDb();
    const double after = m_leveller.update(integrated, double(now) / 1000.0, dt);
    if (std::abs(after - before) > 0.01) {
        applyGain();
    }
}

void SoundChain::setFade(double factor)
{
    // A ramp cut short by a fade set outright (the sleep timer's, each quarter second) still
    // ends: what waits for it, a change of station, goes on.
    const bool ramping = m_fadeTimer.isActive();
    m_fadeTimer.stop();
    m_fade = std::clamp(factor, 0.0, 1.0);
    applyVolume();
    if (ramping) {
        Q_EMIT fadeFinished(m_fade);
    }
}

void SoundChain::rampFade(double to, int ms)
{
    m_fadeFrom = m_fade;
    m_fadeTo = std::clamp(to, 0.0, 1.0);
    m_fadeMs = std::max(ms, 0);
    m_fadeClock.start();
    if (m_fadeMs == 0) {
        m_fadeTimer.stop();
        m_fade = m_fadeTo;
        applyVolume();
        Q_EMIT fadeFinished(m_fade);
        return;
    }
    m_fadeTimer.start();
}

} // namespace radiobird::services
