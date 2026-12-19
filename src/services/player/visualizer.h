#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QVector>

#include <atomic>
#include <cstdint>
#include <vector>

struct mpv_render_context;

namespace radiobird::services {

class MpvHandle;

/// Sound levels for the visualizer, from the player itself: an FFmpeg graph splits the sound,
/// one branch plays, the other is drawn by FFmpeg as a tiny picture that mpv times to the sound.
/// The picture holds both looks side by side, the spectrum (showfreqs) on the left and the wave
/// (showwaves) on the right; it is read through mpv's software render call and turned into
/// numbers, and the app draws its own picture from them.
///
/// The graph never changes while a station plays: mpv rebuilds the whole sound path when
/// lavfi-complex changes, and the sound stops when it is cleared. So the player sets it once,
/// before anything is loaded (Player::ensureStarted), and the mode here only says which half
/// is read and whether numbers are sent at all. Off sends none: no work in the app's thread
/// beyond handing the frame back to mpv. ADR-008.
class Visualizer : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Visualizer)
    Q_PROPERTY(Mode mode READ mode WRITE setMode NOTIFY modeChanged)

public:
    enum class Mode
    {
        Off,
        Bars,
        Wave,
    };
    Q_ENUM(Mode)

    /// Columns in each half of the picture, and so values per frame.
    static constexpr int kColumns = 64;
    static constexpr int kRows = 64;
    /// The wave's frames a second; the spectrum's depend on the sample rate (about 30 a second
    /// at 44.1 and 48 kHz).
    static constexpr int kWaveRate = 30;

    explicit Visualizer(MpvHandle* mpv, QObject* parent = nullptr);
    /// Frees the render context; must happen before the player's handle goes.
    ~Visualizer() override;

    /// False when the libmpv in use has no render API.
    [[nodiscard]] bool isAvailable() const;
    /// Makes the render context, which mpv needs before a file with the graph is loaded. False
    /// when there is none to make, or FFmpeg refused the graph: then the player loads without it.
    bool prepare();
    /// FFmpeg refused the graph; the next load goes without it.
    [[nodiscard]] bool isRefused() const { return m_refused; }
    [[nodiscard]] Mode mode() const { return m_mode; }
    /// Which numbers are sent, if any. Never touches the sound.
    void setMode(Mode mode);

    /// The latest frame. Bars: the level of each band, low to high frequency, 0 to 1. Wave:
    /// the height of the wave in each column, 0 to 1 with silence at 0.5.
    [[nodiscard]] const QList<float>& levels() const { return m_levels; }
    /// The one graph mpv is given, for every mode.
    [[nodiscard]] static QString graph();

Q_SIGNALS:
    void modeChanged(radiobird::services::Visualizer::Mode mode);
    /// A new frame, up to frameRate() times a second.
    void levelsChanged(const QList<float>& levels);
    void failed(const QString& reason);

private:
    static void renderWakeup(void* data);
    bool ensureContext();
    void freeContext();
    [[nodiscard]] const uint32_t* surface() const;
    void renderFrame();
    void readBars();
    void readWave();

    MpvHandle* m_mpv = nullptr;
    mpv_render_context* m_context = nullptr;
    std::atomic_bool m_wakePending{false};
    Mode m_mode = Mode::Off;
    bool m_refused = false;
    std::vector<uint32_t> m_pixels;
    QList<float> m_levels;
};

} // namespace radiobird::services
