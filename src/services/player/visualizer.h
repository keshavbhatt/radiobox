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
/// one branch plays, the other is drawn by FFmpeg as a tiny picture (showfreqs for bars,
/// showwaves for the wave) that mpv times to the sound. The picture is read through mpv's
/// software render call and turned into numbers; the app draws its own bars from them.
///
/// The graph exists only while the mode is not Off: switch it Off whenever the visualizer is
/// not on screen, and the player does no extra work.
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

    /// Columns in the picture, and so values per frame.
    static constexpr int kColumns = 64;
    static constexpr int kRows = 64;

    explicit Visualizer(MpvHandle* mpv, QObject* parent = nullptr);
    /// Frees the render context; must happen before the player's handle goes.
    ~Visualizer() override;

    /// False when the libmpv in use has no render API.
    [[nodiscard]] bool isAvailable() const;
    [[nodiscard]] Mode mode() const { return m_mode; }
    void setMode(Mode mode);
    /// Frames a second, 1 to 60 (default 30). Takes effect when the mode is next set.
    void setFrameRate(int fps);
    [[nodiscard]] int frameRate() const { return m_fps; }

    /// The latest frame. Bars: the level of each band, low to high frequency, 0 to 1. Wave:
    /// the height of the wave in each column, 0 to 1 with silence at 0.5.
    [[nodiscard]] const QList<float>& levels() const { return m_levels; }
    /// The graph mpv is given for a mode; empty for Off.
    [[nodiscard]] static QString graph(Mode mode, int fps);

Q_SIGNALS:
    void modeChanged(radiobird::services::Visualizer::Mode mode);
    /// A new frame, up to frameRate() times a second.
    void levelsChanged(const QList<float>& levels);
    void failed(const QString& reason);

private:
    static void renderWakeup(void* data);
    bool ensureContext();
    void freeContext();
    void renderFrame();
    void readBars();
    void readWave();

    MpvHandle* m_mpv = nullptr;
    mpv_render_context* m_context = nullptr;
    std::atomic_bool m_wakePending{false};
    Mode m_mode = Mode::Off;
    int m_fps = 30;
    std::vector<uint32_t> m_pixels;
    QList<float> m_levels;
};

} // namespace radiobird::services
