#pragma once

#include "services/player/equalizer.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <cmath>

namespace radiobird::services {

class MpvHandle;

/// Evens out loud and quiet stations. It is fed the station's loudness as measured so far
/// (EBU R128, in LUFS) and answers the gain to apply, moving towards target minus measured
/// a little at a time so the change is never heard as a jump.
class LoudnessLeveller
{
public:
    static constexpr double kTargetLufs = -16.0;
    static constexpr double kMinGainDb = -12.0;
    static constexpr double kMaxGainDb = 8.0;
    static constexpr double kStepDbPerSecond = 2.0;
    /// Measured for this long the reading is trusted.
    static constexpr double kSettleSeconds = 3.0;

    /// A new station: start at the gain its known loudness asks for, or at 0 dB.
    void start(double knownLufs = std::nan(""));
    /// A reading after `elapsed` seconds of measuring; returns the gain to apply now, having
    /// moved at most kStepDbPerSecond * dt from the last one.
    double update(double integratedLufs, double elapsed, double dt);

    [[nodiscard]] double gainDb() const { return m_gain; }
    /// The latest trusted reading; NaN before kSettleSeconds.
    [[nodiscard]] double measuredLufs() const { return m_measured; }
    [[nodiscard]] static double gainFor(double lufs);

private:
    double m_gain = 0.0;
    double m_measured = std::nan("");
};

/// What happens to the sound between the stream and the speakers, on one player: the
/// equalizer, loudness levelling, the station's own volume, the listener's volume and mute,
/// and fades. The equalizer and the loudness meter are FFmpeg filters in mpv's audio chain.
///
/// The chain's text ("af") is set only as a stream loads (prepareStream()), never while one
/// plays: mpv rebuilds its filters when "af" changes and skips about a third of a second of
/// sound. So both filters are always there; everything after is a command to the running
/// filters: a band moved, the equalizer off (every band at 0 dB, which is no change at all),
/// a band joining once the sample rate allows it. Levelling off only stops listening to the
/// meter, which leaves the sound as it is.
class SoundChain : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(SoundChain)

public:
    SoundChain(MpvHandle* mpv, Equalizer* equalizer, QObject* parent = nullptr);
    ~SoundChain() override;

    /// The filter text for mpv's "af": the meter, then the equalizer at these gains. FFmpeg
    /// refuses a band at or above half the sample rate, and mpv was seen to crash on a command
    /// sent to such a band, so a band too high for sampleRateHz waits at kParkedHz and 0 dB,
    /// where it changes nothing; 0 means not known yet, taken as 16 kHz, the lowest rate radio
    /// streams use.
    [[nodiscard]] static QString filterChain(const Equalizer::Gains& gains, int sampleRateHz = 0);
    /// Whether a band can sit at its own frequency at this sample rate.
    [[nodiscard]] static bool bandFits(int band, int sampleRateHz);
    /// Where a band waits while the rate cannot carry it: below what 16 kHz carries.
    static constexpr int kParkedHz = 6400;
    /// A stream is about to load: the chain is set again with the gains now, every band the
    /// lowest rate cannot carry parked until setSampleRate() says more.
    void prepareStream();

    [[nodiscard]] int volume() const { return m_volume; }
    void setVolume(int volume);
    [[nodiscard]] bool isMuted() const { return m_muted; }
    void setMuted(bool muted);
    [[nodiscard]] bool isLevelling() const { return m_levelling; }
    void setLevelling(bool on);
    void setStationOffsetDb(double db);
    /// The gain levelling adds now, in dB.
    [[nodiscard]] double levellingGainDb() const { return m_leveller.gainDb(); }

    /// A new station starts: levelling begins at the gain its known loudness asks for.
    void startStation(double knownLufs);
    /// Sound is coming out (levelling measures only then).
    void setSounding(bool sounding);
    /// The stream's sample rate, once known: the highest bands move to their own frequency
    /// when the rate allows them, by command.
    void setSampleRate(int hz);
    [[nodiscard]] double measuredLufs() const { return m_leveller.measuredLufs(); }

    /// The fade factor, 0 to 1, that multiplies the volume: the sleep timer's fade, a fade
    /// between stations, the alarm's slow start.
    [[nodiscard]] double fade() const { return m_fade; }
    /// Sets the factor at once; a ramp under way ends there, with fadeFinished().
    void setFade(double factor);
    /// Moves the fade factor to `to` over `ms`; fadeFinished() when there.
    void rampFade(double to, int ms);

Q_SIGNALS:
    void fadeFinished(double factor);

private:
    void applyFilters();
    [[nodiscard]] double effectiveGain(int band) const;
    [[nodiscard]] Equalizer::Gains effectiveGains() const;
    void applyVolume();
    void applyGain();
    void sendBand(int band, double db);
    void measure(const QVariant& reading);

    MpvHandle* m_mpv = nullptr;
    Equalizer* m_equalizer;
    int m_volume = 80;
    bool m_muted = false;
    bool m_levelling = true;
    double m_stationOffsetDb = 0.0;
    QString m_appliedChain;
    int m_sampleRate = 0;

    LoudnessLeveller m_leveller;
    QElapsedTimer m_sounding;
    qint64 m_lastMeasureMs = 0;

    double m_fade = 1.0;
    double m_fadeFrom = 1.0;
    double m_fadeTo = 1.0;
    int m_fadeMs = 0;
    QElapsedTimer m_fadeClock;
    QTimer m_fadeTimer;
};

} // namespace radiobird::services
