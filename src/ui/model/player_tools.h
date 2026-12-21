#pragma once

#include "ui/model/station.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QRgb>
#include <QStringList>
#include <QTime>

#include <array>

/// What Now playing, the equalizer, the sleep timer, the alarm and the visualizer need of the
/// player, beside what the playing bar shows (sources.h). No call blocks.
namespace radiobox::ui::model {

/// The ten bands, low to high, as their labels under the equalizer read.
inline constexpr int kBandCount = 10;
inline constexpr std::array<int, kBandCount> kBandHertz{32, 64, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
inline constexpr int kBandMinDb = -12;
inline constexpr int kBandMaxDb = 12;

struct EqualizerState
{
    bool on = false;
    /// The preset the bands came from; empty once a band was moved by hand.
    QString preset;
    /// Gains in dB, kBandMinDb to kBandMaxDb, one per band.
    std::array<int, kBandCount> bands{};
    /// The presets to choose from, the built-in ones first.
    QStringList presets;
    /// "Same loudness on every station".
    bool sameLoudness = true;
};

/// "Wake me with a station".
struct AlarmState
{
    bool enabled = false;
    QTime time{6, 30};
    /// Bit (day - 1) for each ISO weekday it rings on; Monday to Friday by default.
    quint8 days = 0x1F;
    /// The station it plays: at least its id and name.
    Station station;
    /// 0 to 100.
    int volume = 45;
    /// Start quietly and get louder over a minute.
    bool rampUp = true;

    [[nodiscard]] bool ringsOn(int isoDay) const { return (days & (1U << (isoDay - 1))) != 0; }
    void setRingsOn(int isoDay, bool on)
    {
        const auto bit = static_cast<quint8>(1U << (isoDay - 1));
        days = on ? static_cast<quint8>(days | bit) : static_cast<quint8>(days & ~bit);
    }
};

/// One stream of a station, as its choice in Now playing names it.
struct StreamChoice
{
    /// "AAC · 192 kbps · stereo", "AAC · 48 kbps · for slow internet".
    QString label;
    bool current = false;
};

/// What Now playing says about the station that plays, beyond its name.
struct StationFacts
{
    /// "Lyon, France"; empty when unknown.
    QString place;
    /// "French"; empty when unknown.
    QString language;
    /// "Jazz, bebop, vocal jazz"; empty when none.
    QString styles;
    /// The stream heard, "AAC · 192 kbps · 44.1 kHz stereo"; empty before it is known.
    QString stream;
    /// Every stream of the station, in the order they are tried.
    QList<StreamChoice> streams;
};

/// In the order the choice shows them: first those in the player's colour (Bars, Wave, Fade), then
/// the Ring, whose rays take it, then those with colours of their own (owner, 2026-12-22). Saved
/// by name, so the order can change.
enum class VisualizerMode
{
    Bars,
    Wave,
    /// Wide bars in the app's colour, solid at the foot and fading to nothing at the top.
    Fade,
    /// The spectrum round a circle with rays, and the wave as a loop inside. Its frames carry
    /// the spectrum's levels and colours, then kRingWaveColumns levels of the wave after them.
    Ring,
    /// Bars in the colours of the rainbow from low to high, with glowing tips and trails.
    Glow,
    /// Thin lines mirrored about the middle, from the spectrum, coloured by the stereo.
    Mirror,
    /// An amplifier's lights: a column of round lights for each band of the spectrum, lit from
    /// the bottom, green, then amber, orange and red at the top.
    Lights,
    Off,
};

/// The wave's levels at the end of a Ring frame.
inline constexpr int kRingWaveColumns = 64;

class PlayerTools : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(PlayerTools)

public:
    using QObject::QObject;
    ~PlayerTools() override = default;

    [[nodiscard]] virtual EqualizerState equalizer() const = 0;
    virtual void setEqualizerOn(bool on) = 0;
    /// Moves one band (clamped); the preset becomes empty.
    virtual void setBand(int band, int db) = 0;
    virtual void applyPreset(const QString& name) = 0;
    /// Every band back to 0.
    virtual void resetEqualizer() = 0;
    virtual void setSameLoudness(bool on) = 0;

    /// Seconds until the sleep timer stops the sound; -1 when it is off.
    [[nodiscard]] virtual int sleepSecondsLeft() const = 0;
    /// The minutes the timer was last started with, for Another time.
    [[nodiscard]] virtual int sleepMinutes() const = 0;
    virtual void startSleep(int minutes) = 0;
    virtual void stopSleep() = 0;

    [[nodiscard]] virtual AlarmState alarm() const = 0;
    virtual void setAlarm(const AlarmState& alarm) = 0;
    /// When the alarm rings next; invalid when it is off.
    [[nodiscard]] virtual QDateTime nextAlarm() const = 0;

    [[nodiscard]] virtual StationFacts facts() const = 0;
    /// Plays the station's stream at `index` of facts().streams.
    virtual void chooseStream(int index) = 0;

    /// The listener's choice of look, or Off; it is kept.
    [[nodiscard]] virtual VisualizerMode visualizerMode() const = 0;
    virtual void setVisualizerMode(VisualizerMode mode) = 0;
    /// Whether frames are wanted: only while a visualizer is on screen. Off, the player does no
    /// work for it.
    virtual void setVisualizerRunning(bool running) = 0;
    [[nodiscard]] virtual bool isVisualizerRunning() const = 0;

Q_SIGNALS:
    void equalizerChanged();
    void sleepChanged();
    void alarmChanged();
    /// The alarm's time went by while the computer slept, longer ago than it still rings for.
    void alarmMissed(const QDateTime& when);
    /// The alarm set for `time` rang and plays `station`; `rampUp`: it starts very quietly and gets
    /// louder over a minute, so its first seconds can sound like nothing.
    void alarmRang(const QTime& time, const QString& station, bool rampUp);
    void factsChanged();
    void visualizerModeChanged();
    /// A new frame: for the looks drawn from the spectrum, the height of each column low to
    /// high, 0 to 1 (a loud one may pass 1), with `colours` the colour of each column (the left
    /// channel's share in red, the right's in blue, both in green, as bright as it is loud;
    /// may be empty); for Wave, the wave's height in each column with silence at 0.5.
    void levelsChanged(const QList<float>& levels, const QList<QRgb>& colours);
};

} // namespace radiobox::ui::model
