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
    /// Marks on each side of the circle, low to high; fewer on a small ring, so it is not
    /// crowded (owner, 2026-12-20).
    static constexpr int kMarks = 64;
    static constexpr int kMarksSmall = 40;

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

/// An amplifier's lights without the amplifier: a column of round lights for each band of the
/// spectrum, low notes on the left, lit from the bottom as loud as the band is. Green for the
/// lower half, then amber, orange, and red at the top; unlit lights stay dark in their own
/// colour, as lamps do. A light is lit only while the sound reaches it: on at once, off a little
/// slower, nothing held (owner, 2026-12-20). The loudest of the last seconds reaches nine tenths
/// of the column, so beats move the columns instead of keeping them at the top; only a louder
/// one lights the top. The columns stand on the bottom of the box, as many lights high as fit.
class LightsLook : public VisualizerLook
{
public:
    /// Columns, as the mock draws them.
    static constexpr int kColumns = 32;
    /// Lights in a column at most, and at least.
    static constexpr int kMostRows = 12;
    static constexpr int kLeastRows = 4;

    void paint(QPainter& painter, const QRect& box, const VisualizerFrame& frame, double dt) override;
    [[nodiscard]] bool isSettled() const override { return m_settled; }
    void reset() override;
    /// Where the lamps go in the view's box: in from its edges by as far as their glow reaches.
    [[nodiscard]] static QRect roomFor(const QRect& box);
    /// Lights in each column in a room of this size.
    [[nodiscard]] static int rowsFor(const QSize& room);

private:
    void makeLamps(int side, qreal ratio, bool dark);

    QList<float> m_shown;
    /// The loudest of the last seconds, which the column's height is measured against.
    float m_loudest = 0;
    bool m_settled = true;
    /// For each colour, lit and unlit, made once for the size and theme.
    QList<QImage> m_lit;
    QList<QImage> m_unlit;
    int m_lampSide = 0;
    qreal m_lampRatio = 1;
    bool m_lampsDark = false;
};

/// Wide bars close together in the app's colour, one for each band of the spectrum, low notes on
/// the left: solid at the foot and fading to nothing at the top, so no bar has a hard edge; in
/// the dark theme the taller a bar, the lighter its upper part. Faint lines cross the back at
/// each quarter of the height. A bar rises at once and falls a little slower; nothing is held.
/// Heights are measured against the loudest of the last seconds, as the lights are (owner,
/// 2026-12-20, after his video).
class FadeLook : public VisualizerLook
{
public:
    /// Fewer, wider bars than Bars draws in the same room: this share of them.
    static constexpr double kShare = 0.45;
    static constexpr int kFewest = 12;

    void paint(QPainter& painter, const QRect& box, const VisualizerFrame& frame, double dt) override;
    [[nodiscard]] bool isSettled() const override { return m_settled; }
    void reset() override;
    /// Bars drawn when the view asks for `bars`.
    [[nodiscard]] static int countFor(int bars);

private:
    QList<float> m_shown;
    float m_loudest = 0;
    bool m_settled = true;
};

} // namespace radiobox::ui::player
