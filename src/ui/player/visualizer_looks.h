#pragma once

#include "ui/player/visualizer_motion.h"

#include <QColor>
#include <QHash>
#include <QImage>
#include <QList>
#include <QRect>


class QPainter;

namespace radiobox::ui::player {

/// One look of the visualizer: draws a frame into a box, `dt` seconds after the last time it
/// drew. A look keeps what moves on its own between frames (a falling peak, a trail).
class VisualizerLook
{
public:
    VisualizerLook() = default;
    virtual ~VisualizerLook() = default;
    VisualizerLook(const VisualizerLook&) = delete;
    VisualizerLook& operator=(const VisualizerLook&) = delete;
    VisualizerLook(VisualizerLook&&) = delete;
    VisualizerLook& operator=(VisualizerLook&&) = delete;

    virtual void paint(QPainter& painter, const QRect& box, const VisualizerFrame& frame, double dt) = 0;
    /// Nothing moves any more without a new frame.
    [[nodiscard]] virtual bool isSettled() const { return true; }
    /// Forgets what moved, as for another station or look.
    virtual void reset() {}
    void setBars(int bars) { m_bars = std::max(1, bars); }
    [[nodiscard]] int bars() const { return m_bars; }

protected:
    /// The level of bar `bar` of `bars`: the loudest of its columns when there are more columns
    /// than bars, else the columns' levels spread over the bars.
    [[nodiscard]] static float levelOf(const QList<float>& levels, int bar, int bars);

private:
    int m_bars = 1;
};

/// Bars in the app's colour rising from the bottom, from a faint foot to the full colour at a
/// rounded top, falling back more slowly than they rise, each with a small peak that waits and
/// then drops.
class BarsLook : public VisualizerLook
{
public:
    void paint(QPainter& painter, const QRect& box, const VisualizerFrame& frame, double dt) override;
    [[nodiscard]] bool isSettled() const override { return m_settled; }
    void reset() override;

private:
    const QImage& capFor(int width, const QColor& colour);

    QList<float> m_shown;
    QList<float> m_peaks;
    QList<float> m_holds;
    bool m_settled = true;
    QImage m_strip;
    QColor m_stripColour;
    QHash<int, QImage> m_caps;
    QColor m_capColour;
};

/// The wave across the middle, a smooth line in the app's colour with a soft glow.
class WaveLook : public VisualizerLook
{
public:
    void paint(QPainter& painter, const QRect& box, const VisualizerFrame& frame, double dt) override;
};

/// One thin column a pixel across the width, low notes on the left, each as
/// bright as its note is loud and fading from the middle to its tip, mirrored about a band
/// of full colour in the middle. In the dark theme the colours are FFmpeg's own: white where
/// both channels are alike, gold where the left is louder, blue where the right is; in the
/// light theme the text colour, a deep amber and a deep blue.
class MirrorLook : public VisualizerLook
{
public:
    /// How the height is split: each half's columns, and the band between.
    static constexpr double kHalfShare = 184.0 / 400.0;
    static constexpr double kBandShare = 32.0 / 400.0;

    void paint(QPainter& painter, const QRect& box, const VisualizerFrame& frame, double dt) override;

private:
    QImage m_picture;
    QList<float> m_heights;
    QList<float> m_inks;
};

/// Bars in the colours of the rainbow from the low notes to the high ones, that follow the
/// sound smoothly, each leaving a soft trail as it falls and glowing at its tip.
class GlowLook : public VisualizerLook
{
public:
    void paint(QPainter& painter, const QRect& box, const VisualizerFrame& frame, double dt) override;
    [[nodiscard]] bool isSettled() const override { return m_settled; }
    void reset() override;

private:
    void makeSprites(bool dark);

    QList<float> m_smooth;
    QList<float> m_smear;
    bool m_settled = true;
    QList<QImage> m_sprites;
    QList<QImage> m_trails;
    QList<QColor> m_hues;
    bool m_spritesDark = false;
};

/// The spectrum round a circle, the low notes at the bottom rising on both sides to the high
/// ones at the top: on the circle a rounded mark for each note in the colours of the rainbow,
/// growing with it, and out from it a soft ray of the app colour, longer where the sound is
/// louder, fading to nothing. Inside, the wave closed into a loop. The middle stays empty.
/// Frames carry the spectrum, then model::kRingWaveColumns levels of the wave.
class RingLook : public VisualizerLook
{
public:
    /// Marks on each side of the circle, low to high.
    static constexpr int kMarks = 64;

    void paint(QPainter& painter, const QRect& box, const VisualizerFrame& frame, double dt) override;
    [[nodiscard]] bool isSettled() const override { return m_settled; }
    void reset() override;

private:
    void makeRay(const QColor& colour, bool dark);

    QList<float> m_spectrum;
    QImage m_ray;
    QColor m_rayColour;
    bool m_rayDark = false;
    QList<float> m_shown;
    QList<QColor> m_hues;
    bool m_huesDark = false;
    bool m_settled = true;
};

} // namespace radiobox::ui::player
