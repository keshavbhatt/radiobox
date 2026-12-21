#include "ui/player/visualizer_looks.h"

#include "tk/ui/style.h"
#include "tk/ui/tokens.h"
#include "ui/model/player_tools.h"

#include <QPainter>
#include <QPainterPath>
#include <QWidget>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <numbers>

using namespace tk::ui;

namespace radiobox::ui::player {

namespace {

/// The colours of the view a look paints on: the player's own accent when it has one (Settings,
/// Appearance, Player in the cover's colours), else the app's.
const tk::ui::Tokens& coloursOf(const QPainter& painter)
{
    return tk::ui::tokens(dynamic_cast<const QWidget*>(painter.device()));
}

// Bars, in px at the base text size where it says so.
constexpr int kGap = 3;
/// The bars' foot: the app colour at this strength.
constexpr float kFoot = 0.22F;
/// A bar never quite vanishes, so silence still shows where the bars stand.
constexpr float kLeast = 0.03F;
/// Rows of the bars' colour run, stretched over each bar.
constexpr int kStripRows = 128;
/// Seconds a peak waits at the top before it drops, and how fast it drops, heights a second.
constexpr double kPeakWait = 0.35;
constexpr double kPeakDrop = 0.8;
constexpr int kPeakLine = 2;
/// How near counts as there, for stopping when nothing moves.
constexpr float kNear = 0.002F;

// Wave, px at the base text size.
constexpr int kWaveLine = 2;
constexpr int kWaveGlow = 7;
constexpr double kWaveGlowAlpha = 0.3;
constexpr double kWaveLift = 1.8;

// Glow: how quickly its trail follows the bar (shares a second), the glow at each tip and the
// trail behind it (in bar widths), and the round sprite's size and how fast its light falls off.
constexpr double kTrail = 3;
constexpr double kTipGlow = 3;
/// The glow at a tip is also kept to this share of the height: in the short view of Now playing
/// glows four bars wide ran into each other in one band. Three bars wide (owner, 2026-12-20:
/// a little less glow full screen too), neighbours at different heights stand apart.
constexpr double kTipGlowOfHeight = 0.07;
constexpr double kTrailWidth = 2.5;
constexpr int kSprite = 64;
constexpr double kSpriteCore = 0.12;
constexpr double kSpriteFall = 3;
constexpr int kTrailSprite = 16;
// Mirror: a column is at full strength from this height up, fainter below it, so that the band
// in the middle is bright only where there is sound and not one hard-edged strip; and the
// picture fades in and out over this share of its width at each end.
constexpr float kMirrorFullAt = 0.25F;
constexpr double kMirrorEnds = 0.04;
// The tallest a column stands, of its half, and the level up to which it stands as loud as it
// is; louder ones bend towards the tallest instead of being cut flat at the edge (owner,
// 2026-12-20: the loud columns ran out of the picture, so a beat could not be seen).
constexpr float kMirrorReach = 0.86F;
constexpr float kMirrorKnee = 0.6F;

// Ring, in units of a 400 wide square that the ring is drawn in, as the mock draws it: the
// circle's radius, how far a mark reaches each way and a ray out, where rays start, the loop's
// radius and swing, and the strokes.
constexpr double kRingUnits = 420;
constexpr double kRingRadius = 120;
constexpr double kMarkReach = 7;
constexpr double kMarkLeast = 1;
constexpr double kRayFrom = 12;
constexpr double kRayReach = 74;
constexpr double kLoopRadius = 92;
constexpr double kLoopSwing = 16;
constexpr double kMarkWidth = 3;
constexpr double kRayWidth = 2.4;
constexpr double kRayHalo = 3;
constexpr double kLoopWidth = 1.6;
/// The ray's picture, px along it.
constexpr int kRaySprite = 128;
/// A ring smaller than this many px across is drawn for its size, as the mock draws it in Now
/// playing: fewer marks, shorter rays, so its circle can be larger.
constexpr int kRingSmallBelow = 480;
constexpr double kRingRadiusSmall = 148;
constexpr double kRayReachSmall = 44;
constexpr double kLoopRadiusSmall = 116;

// Lights: a lamp's width as a share of its cell, so dark lamps stand apart.
constexpr double kLamp = 0.7;
/// The glow round a lit lamp, as a share of its width, past its edge.
constexpr double kLampGlow = 0.45;
/// From the bottom: green up to this share of the column, then amber, orange and red.
constexpr double kGreenTo = 0.5;
constexpr double kAmberTo = 0.7;
constexpr double kOrangeTo = 0.83;
/// The dark lamps fade into the page towards the top of the columns, from this share of their
/// height up to the top row, where this much of them is left (owner, 2026-12-20: "merge
/// smoothly rather than look like a rigid rectangle"). Lit lamps keep their full strength.
constexpr double kUnlitFadeFrom = 0.3;
constexpr double kUnlitTopLeft = 0.08;

// Every bar look's motion (BarHeights): how quickly the loudest remembered fades, and the time
// constants (seconds) to rise and to fall, in a box up to kShortUpTo px tall and in one from
// kTallFrom px up, eased between (owner, 2026-12-21: Bars jumped far more than Glow). A full
// screen bar covers several times the pixels for the same share, so it moves a little gentler.
constexpr double kLoudestFades = 3.0;
constexpr double kRise = 0.03;
constexpr double kRiseTall = 0.05;
constexpr double kFall = 0.14;
constexpr double kFallTall = 0.2;
constexpr int kShortUpTo = 240;
constexpr int kTallFrom = 720;

/// The rainbow stops short of coming back to red.
constexpr double kHueSpan = 300.0 / 360.0;

float clamped(float level)
{
    return std::isfinite(level) ? std::clamp(level, 0.0F, 1.0F) : 0.0F;
}

/// Premultiplied ARGB from colour parts 0 to 255 and a strength 0 to 1.
QRgb premultiplied(float alpha, float red, float green, float blue, float strength)
{
    const auto part = [strength](float x) { return static_cast<uint32_t>((x * strength) + 0.5F); };
    return (part(alpha) << 24U) | (part(red) << 16U) | (part(green) << 8U) | part(blue);
}

/// 0 in a short box, 1 in a tall one, eased between.
double tallness(int high)
{
    const double t = std::clamp(static_cast<double>(high - kShortUpTo) / (kTallFrom - kShortUpTo), 0.0, 1.0);
    return t * t * (3 - (2 * t));
}

} // namespace

// ---- BarHeights ----

void BarHeights::reset()
{
    m_shown.clear();
    m_loudest = 0;
    m_settled = true;
}

void BarHeights::listen(const QList<float>& levels, double dt, float leastLoudest)
{
    float loudestNow = 0;
    for (const float level : levels) {
        loudestNow = std::max(loudestNow, clamped(level));
    }
    m_loudest = std::max({loudestNow, m_loudest * static_cast<float>(std::exp(-dt / kLoudestFades)), leastLoudest});
}

float BarHeights::measured(float level) const
{
    return m_loudest > 0 ? std::min(kHeadroom, clamped(level) / m_loudest * kHeadroom) : 0.0F;
}

double BarHeights::riseTime(int high)
{
    return kRise + ((kRiseTall - kRise) * tallness(high));
}

double BarHeights::fallTime(int high)
{
    return kFall + ((kFallTall - kFall) * tallness(high));
}

void BarHeights::move(const QList<float>& targets, double dt, int high)
{
    if (m_shown.size() != targets.size()) {
        m_shown.assign(targets.size(), 0.0F);
    }
    const auto rise = static_cast<float>(1 - std::exp(-dt / riseTime(high)));
    const auto fall = static_cast<float>(1 - std::exp(-dt / fallTime(high)));
    bool settled = true;
    for (qsizetype i = 0; i < targets.size(); ++i) {
        const float target = std::min(kHeadroom, clamped(targets.at(i)));
        float& shown = m_shown[i];
        shown += (target - shown) * (target >= shown ? rise : fall);
        settled = settled && std::abs(shown - target) < kNear;
    }
    m_settled = settled;
}

float VisualizerLook::levelOf(const QList<float>& levels, int bar, int bars)
{
    if (levels.isEmpty()) {
        return 0;
    }
    const auto count = static_cast<int>(levels.size());
    if (count == 1 || bars <= 1) {
        return levels.constFirst();
    }
    if (count >= bars) {
        const int from = static_cast<int>(static_cast<qint64>(bar) * count / bars);
        const int to = std::max(from + 1, static_cast<int>(static_cast<qint64>(bar + 1) * count / bars));
        return *std::max_element(levels.cbegin() + from, levels.cbegin() + std::min(to, count));
    }
    const double at = static_cast<double>(bar) * (count - 1) / (bars - 1);
    const auto low = static_cast<qsizetype>(std::floor(at));
    const qsizetype high = std::min<qsizetype>(low + 1, count - 1);
    const auto t = static_cast<float>(at - static_cast<double>(low));
    return (levels.at(low) * (1 - t)) + (levels.at(high) * t);
}

// ---- Bars ----

void BarsLook::reset()
{
    m_heights.reset();
    m_peaks.clear();
    m_holds.clear();
    m_settled = true;
}

const QImage& BarsLook::capFor(int width, const QColor& colour)
{
    if (colour != m_capColour) {
        m_caps.clear();
        m_capColour = colour;
    }
    auto found = m_caps.find(width);
    if (found == m_caps.end()) {
        // The top half of a circle as wide as the bar.
        QImage cap(width, (width + 1) / 2, QImage::Format_ARGB32_Premultiplied);
        cap.fill(Qt::transparent);
        QPainter p(&cap);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(colour);
        p.drawEllipse(QRectF(0, 0, width, width));
        p.end();
        found = m_caps.insert(width, cap);
    }
    return found.value();
}

void BarsLook::paint(QPainter& painter, const QRect& box, const VisualizerFrame& frame, double dt)
{
    const int count = bars();
    if (m_peaks.size() != static_cast<qsizetype>(count)) {
        m_heights.reset();
        m_peaks.assign(count, kLeast);
        m_holds.assign(count, 0.0F);
    }
    const int gap = scaled(kGap);
    const double step = static_cast<double>(box.width() + gap) / count;
    if (step - gap < 1) {
        return;
    }
    const QColor accent = coloursOf(painter).accent;
    // Each bar runs from the faint foot to the full colour at its own top, as the mocks draw it:
    // one strip of that run, made once, is stretched over each bar.
    if (m_strip.isNull() || m_stripColour != accent) {
        QColor foot = accent;
        foot.setAlphaF(static_cast<double>(kFoot));
        m_strip = QImage(1, kStripRows, QImage::Format_ARGB32_Premultiplied);
        QPainter strip(&m_strip);
        strip.setCompositionMode(QPainter::CompositionMode_Source);
        QLinearGradient run(0, kStripRows, 0, 0);
        run.setColorAt(0, foot);
        run.setColorAt(1, accent);
        strip.fillRect(m_strip.rect(), run);
        m_stripColour = accent;
    }
    m_heights.listen(frame.levels, dt);
    QList<float> targets(count);
    for (int i = 0; i < count; ++i) {
        targets[i] = std::max(kLeast, m_heights.measured(levelOf(frame.levels, i, count)));
    }
    m_heights.move(targets, dt, box.height());
    bool settled = m_heights.isSettled();
    for (int i = 0; i < count; ++i) {
        const float shown = m_heights.at(i);
        float& peak = m_peaks[i];
        float& wait = m_holds[i];
        if (shown >= peak) {
            peak = shown;
            wait = static_cast<float>(kPeakWait);
        } else if (wait > 0) {
            wait -= static_cast<float>(dt);
        } else {
            peak = std::max(shown, peak - static_cast<float>(kPeakDrop * dt));
        }
        settled = settled && peak - shown < kNear;
    }
    m_settled = settled;

    QColor peakColour = mix(accent, coloursOf(painter).text, 0.3);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const int line = scaled(kPeakLine);
    const int bottom = box.top() + box.height();
    // The peak's line stands on top of the tallest bar, and stays in the box too.
    const int room = std::max(1, box.height() - line);
    for (int i = 0; i < count; ++i) {
        const int left = box.left() + static_cast<int>(std::lround(i * step));
        const int width = std::max(1, box.left() + static_cast<int>(std::lround((i * step) + step - gap)) - left);
        const int high = std::clamp(static_cast<int>(std::lround(static_cast<double>(m_heights.at(i)) * room)), 1, room);
        const QImage& cap = capFor(width, accent);
        if (high > cap.height()) {
            const double from = static_cast<double>(kStripRows) * cap.height() / high;
            painter.drawImage(QRectF(left, bottom - high + cap.height(), width, high - cap.height()), m_strip,
                              QRectF(0, from, 1, kStripRows - from));
            painter.drawImage(QPoint(left, bottom - high), cap);
        } else {
            painter.drawImage(QRect(left, bottom - high, width, high), m_strip);
        }
        if (m_peaks.at(i) > m_heights.at(i) + 0.01F) {
            const int y = bottom - std::min(room, static_cast<int>(std::lround(static_cast<double>(m_peaks.at(i)) * room)));
            painter.fillRect(QRect(left, y - line, width, line), peakColour);
        }
    }
}

// ---- Wave ----

void WaveLook::paint(QPainter& painter, const QRect& box, const VisualizerFrame& frame, double /*dt*/)
{
    const QList<float>& levels = frame.levels;
    const int count = std::max<int>(2, static_cast<int>(levels.size()));
    QList<QPointF> points;
    points.reserve(count);
    for (int i = 0; i < count; ++i) {
        const qreal x = box.left() + (static_cast<qreal>(i) * box.width() / (count - 1));
        // Lifted, and rounded off as it nears the edges: a radio station's sound seldom swings
        // past a third of the way out, and a wave that small looked flat.
        const qreal swing = levels.size() == count ? (static_cast<qreal>(clamped(levels.at(i))) - 0.5) * 2.0 : 0.0;
        const qreal level = 0.5 + (0.5 * std::tanh(swing * kWaveLift));
        points << QPointF(x, box.top() + ((1.0 - level) * box.height()));
    }
    // Through the middle of each step, curving at each point: smooth, and still on the sound.
    // Flattened once into a line of short steps, which the painter strokes far quicker than
    // curves.
    QPainterPath curve(points.constFirst());
    for (int i = 1; i + 1 < count; ++i) {
        curve.quadTo(points.at(i), (points.at(i) + points.at(i + 1)) / 2);
    }
    curve.lineTo(points.constLast());
    const QList<QPolygonF> parts = curve.toSubpathPolygons();
    if (parts.isEmpty()) {
        return;
    }
    QPolygonF wave = parts.constFirst();
    // The polygon may come closed; the line is not.
    if (wave.size() > 2 && wave.constFirst() == wave.constLast()) {
        wave.removeLast();
    }
    // Drawn with hairlines only, a few times over with small offsets: the painter draws a
    // hairline about twenty times quicker than a wider line, which on a tall zigzag took
    // several milliseconds a paint. Two faint ones on either side of it, across, give the soft
    // light (four, one on each side, cost a third more for a light that looked the same); two
    // strong ones close together, the line itself. The cost grows with the line's length.
    const QColor accent = coloursOf(painter).accent;
    const qreal px = 1.0 / (painter.device() != nullptr ? painter.device()->devicePixelRatioF() : 1.0);
    const qreal reach = scaled(kWaveGlow) * 0.2;
    QColor soft = accent;
    soft.setAlphaF(static_cast<float>(kWaveGlowAlpha));
    QPen pen(soft, 0);
    pen.setCosmetic(true);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(Qt::NoBrush);
    const auto at = [&painter, &wave](qreal dx, qreal dy) {
        painter.translate(dx, dy);
        painter.drawPolyline(wave);
        painter.translate(-dx, -dy);
    };
    painter.setPen(pen);
    at(-reach, -reach);
    at(reach, reach);
    pen.setColor(accent);
    painter.setPen(pen);
    const qreal line = std::max(px, static_cast<qreal>(scaled(kWaveLine)) - px);
    at(0, 0);
    at(line / 2, line / 2);
}

// ---- Mirror ----

void MirrorLook::paint(QPainter& painter, const QRect& box, const VisualizerFrame& frame, double /*dt*/)
{
    const qreal ratio = painter.device() != nullptr ? painter.device()->devicePixelRatioF() : 1.0;
    const auto width = static_cast<int>(std::lround(box.width() * ratio));
    const auto height = static_cast<int>(std::lround(box.height() * ratio));
    if (width < 2 || height < 4) {
        return;
    }
    if (m_picture.width() != width || m_picture.height() != height) {
        m_picture = QImage(width, height, QImage::Format_ARGB32_Premultiplied);
    }
    m_picture.setDevicePixelRatio(ratio);
    // Each half 184 of 400 rows, the band the rest.
    const int half = std::max(1, static_cast<int>(std::lround(height * kHalfShare)));
    const int band = height - (2 * half);

    // Each pixel column's height and colour, read between the spectrum's columns.
    const QList<float>& levels = frame.levels;
    const QList<QRgb>& colours = frame.colours;
    const auto count = static_cast<int>(levels.size());
    const bool coloured = colours.size() == levels.size();
    const bool dark = coloursOf(painter).dark;
    const QColor text = coloursOf(painter).text;
    // The light theme's inks for both channels alike, the left louder, the right louder.
    const std::array<float, 3> both{static_cast<float>(text.redF()), static_cast<float>(text.greenF()),
                                    static_cast<float>(text.blueF())};
    constexpr std::array<float, 3> kLeftInk{0.71F, 0.35F, 0.03F};
    constexpr std::array<float, 3> kRightInk{0.11F, 0.37F, 0.79F};
    m_heights.assign(width, 0.0F);
    m_inks.assign(qsizetype(width) * 4, 0.0F);
    for (int x = 0; x < width && count > 0; ++x) {
        const double at = count == 1 ? 0 : static_cast<double>(x) * (count - 1) / std::max(1, width - 1);
        const auto low = static_cast<int>(at);
        const int high = std::min(low + 1, count - 1);
        const auto t = static_cast<float>(at - low);
        const float level = (levels.at(low) * (1 - t)) + (levels.at(high) * t);
        const float heard = std::isfinite(level) ? std::max(0.0F, level) : 0.0F;
        const float bent = heard <= kMirrorKnee
                               ? heard
                               : kMirrorKnee + ((1 - kMirrorKnee) * std::tanh((heard - kMirrorKnee) / (1 - kMirrorKnee)));
        m_heights[x] = kMirrorReach * bent;
        float r = 0;
        float g = 0;
        float b = 0;
        if (coloured) {
            const QRgb one = colours.at(low);
            const QRgb two = colours.at(high);
            const auto between = [t](int a, int z) {
                return ((static_cast<float>(a) * (1 - t)) + (static_cast<float>(z) * t)) / 255.0F;
            };
            r = between(qRed(one), qRed(two));
            g = between(qGreen(one), qGreen(two));
            b = between(qBlue(one), qBlue(two));
        } else {
            r = g = b = std::min(1.0F, 0.3F + level);
        }
        // Fainter where quiet, and at the two ends of the picture.
        const double edge = std::min(x + 0.5, width - x - 0.5) / (width * kMirrorEnds);
        const auto ends = static_cast<float>(std::min(1.0, edge));
        const float presence = std::sqrt(std::min(1.0F, heard / kMirrorFullAt)) * ends * ends;
        const float strength = std::max({r, g, b}) * presence;
        r *= presence;
        g *= presence;
        b *= presence;
        float* ink = &m_inks[qsizetype(x) * 4];
        ink[0] = strength * 255;
        if (dark) {
            ink[1] = r * 255;
            ink[2] = g * 255;
            ink[3] = b * 255;
        } else if (strength > 0) {
            // How much is in both channels, and how much more in one of them.
            const float alike = std::min(r, b);
            const float left = r - alike;
            const float right = b - alike;
            const float total = std::max(alike + left + right, 1e-3F);
            for (size_t c = 0; c < 3; ++c) {
                const float mixed = ((alike * both.at(c)) + (left * kLeftInk.at(c)) + (right * kRightInk.at(c))) / total;
                ink[c + 1] = mixed * strength * 255;
            }
        }
    }

    // The upper half, column by column: a column is as bright as its note at the band and
    // fades in a straight line to nothing at its tip, as FFmpeg draws its bars.
    m_picture.fill(Qt::transparent);
    const auto stride = static_cast<qsizetype>(m_picture.bytesPerLine() / static_cast<int>(sizeof(QRgb)));
    auto* pixels = reinterpret_cast<QRgb*>(m_picture.bits());
    for (int x = 0; x < width; ++x) {
        const float level = m_heights.at(x);
        const float* ink = &m_inks.at(qsizetype(x) * 4);
        if (level <= 0 || ink[0] <= 0) {
            continue;
        }
        const int rows = std::min(half, static_cast<int>(std::ceil((level * static_cast<float>(half)) - 0.5F)));
        QRgb* at = pixels + (stride * (half - 1)) + x;
        for (int d = 0; d < rows; ++d, at -= stride) {
            const float reached = (static_cast<float>(d) + 0.5F) / static_cast<float>(half);
            *at = premultiplied(ink[0], ink[1], ink[2], ink[3], 1 - (reached / level));
        }
    }
    // The band, then the lower half as the upper one turned over.
    QRgb* bandRow = pixels + (stride * half);
    for (int x = 0; x < width; ++x) {
        const float* ink = &m_inks.at(qsizetype(x) * 4);
        bandRow[x] = m_heights.at(x) > 0 ? premultiplied(ink[0], ink[1], ink[2], ink[3], 1) : 0;
    }
    const auto rowBytes = static_cast<size_t>(width) * sizeof(QRgb);
    for (int y = 1; y < band; ++y) {
        std::memcpy(bandRow + (stride * y), bandRow, rowBytes);
    }
    for (int d = 0; d < half; ++d) {
        std::memcpy(pixels + (stride * (half + band + d)), pixels + (stride * (half - 1 - d)), rowBytes);
    }
    painter.drawImage(box.topLeft(), m_picture);
}

// ---- Glow ----

void GlowLook::reset()
{
    m_heights.reset();
    m_smear.clear();
    m_settled = true;
}

void GlowLook::makeSprites(bool dark)
{
    const int count = bars();
    m_spritesDark = dark;
    m_hues.clear();
    m_sprites.clear();
    m_trails.clear();
    for (int i = 0; i < count; ++i) {
        const double hue = kHueSpan * i / std::max(1, count);
        const QColor colour = dark ? QColor::fromHsvF(static_cast<float>(hue), 0.75F, 1.0F)
                                   : QColor::fromHsvF(static_cast<float>(hue), 0.85F, 0.78F);
        m_hues << colour;
        // A round light: full in its core, falling off quickly to its edge.
        QImage sprite(kSprite, kSprite, QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < kSprite; ++y) {
            auto* row = reinterpret_cast<QRgb*>(sprite.scanLine(y));
            for (int x = 0; x < kSprite; ++x) {
                const double dx = ((x + 0.5) / kSprite) - 0.5;
                const double dy = ((y + 0.5) / kSprite) - 0.5;
                const double r = std::sqrt((dx * dx) + (dy * dy));
                double light = 0;
                if (r <= kSpriteCore) {
                    light = 1;
                } else if (r < 0.5) {
                    light = std::pow(1 - ((r - kSpriteCore) / (0.5 - kSpriteCore)), kSpriteFall);
                }
                row[x] = premultiplied(255, static_cast<float>(colour.redF() * 255),
                                       static_cast<float>(colour.greenF() * 255),
                                       static_cast<float>(colour.blueF() * 255), static_cast<float>(light));
            }
        }
        m_sprites << sprite;
        // The trail: soft across, fading towards both ends.
        QImage trail(kTrailSprite, kTrailSprite * 2, QImage::Format_ARGB32_Premultiplied);
        for (int y = 0; y < trail.height(); ++y) {
            const double along = std::sin(std::numbers::pi * (y + 0.5) / trail.height());
            auto* row = reinterpret_cast<QRgb*>(trail.scanLine(y));
            for (int x = 0; x < kTrailSprite; ++x) {
                const double across = 1 - std::abs((2 * (x + 0.5) / kTrailSprite) - 1);
                const double light = 0.6 * along * across * across * across;
                row[x] = premultiplied(255, static_cast<float>(colour.redF() * 255),
                                       static_cast<float>(colour.greenF() * 255),
                                       static_cast<float>(colour.blueF() * 255), static_cast<float>(light));
            }
        }
        m_trails << trail;
    }
}

void GlowLook::paint(QPainter& painter, const QRect& box, const VisualizerFrame& frame, double dt)
{
    const int count = bars();
    if (m_smear.size() != static_cast<qsizetype>(count)) {
        m_heights.reset();
        m_smear.assign(count, 0.0F);
    }
    const bool dark = coloursOf(painter).dark;
    if (m_sprites.size() != count || m_spritesDark != dark) {
        makeSprites(dark);
    }
    m_heights.listen(frame.levels, dt);
    QList<float> targets(count);
    for (int i = 0; i < count; ++i) {
        targets[i] = m_heights.measured(levelOf(frame.levels, i, count));
    }
    m_heights.move(targets, dt, box.height());
    const auto trail = static_cast<float>(std::min(1.0, kTrail * dt));
    bool settled = m_heights.isSettled();
    for (int i = 0; i < count; ++i) {
        m_smear[i] += (m_heights.at(i) - m_smear[i]) * trail;
        settled = settled && std::abs(m_smear[i] - m_heights.at(i)) < kNear;
    }
    m_settled = settled;

    // The columns are laid in from the sides by as far as a glow or a trail reaches past its
    // column (measured on the wider cells of the whole box, so it is never short), and they
    // reach the top less the glow round a tip: the light stays inside the box.
    const double wide = static_cast<double>(box.width()) / count;
    const double side = std::max(std::min(wide * kTipGlow, box.height() * kTipGlowOfHeight), wide * kTrailWidth / 2);
    const double left = box.left() + side;
    const double cell = std::max(0.0, box.width() - (2 * side)) / count;
    const double glowMost = std::min(cell * kTipGlow, box.height() * kTipGlowOfHeight);
    const double reach = std::max(0.0, (box.height() - glowMost) / static_cast<double>(BarHeights::kHeadroom));
    const double bottom = box.top() + box.height();
    const double highest = box.top() + glowMost;
    const auto tipOf = [&](float share) { return std::max(highest, bottom - (reach * static_cast<double>(share))); };
    // The soft light, straight onto the picture: in the dark theme added to what is under it,
    // so lights that overlap grow brighter. Laid on a half-size layer and stretched instead,
    // the stretching of the whole box cost more than the lights.
    painter.save();
    if (dark) {
        painter.setCompositionMode(QPainter::CompositionMode_Plus);
    }
    for (int i = 0; i < count; ++i) {
        const double x = left + ((i + 0.5) * cell);
        const double tip = tipOf(m_heights.at(i));
        const double tail = tipOf(m_smear.at(i));
        const double strength = std::sqrt(static_cast<double>(m_heights.at(i)));
        const double across = cell * kTrailWidth * strength;
        if (std::abs(tail - tip) > 1 && across > 1) {
            painter.drawImage(QRectF(x - (across / 2), std::min(tip, tail), across, std::abs(tail - tip)), m_trails.at(i));
        }
        const double radius = std::min(cell * kTipGlow, box.height() * kTipGlowOfHeight) * strength;
        if (radius > 1) {
            painter.drawImage(QRectF(x - radius, tip - radius, 2 * radius, 2 * radius), m_sprites.at(i));
        }
    }
    painter.restore();

    // The bars themselves, crisp, and a bright dot at each tip.
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    for (int i = 0; i < count; ++i) {
        const double x = left + ((i + 0.5) * cell);
        const double tip = tipOf(m_heights.at(i));
        const double strength = std::sqrt(static_cast<double>(m_heights.at(i)));
        const double thick = std::max(1.0, cell / 3 * strength);
        painter.fillRect(QRectF(x - (thick / 2), tip, thick, bottom - tip), m_hues.at(i));
        if (strength > 0.05) {
            painter.setBrush(dark ? mix(m_hues.at(i), coloursOf(painter).text, 0.5) : m_hues.at(i));
            painter.drawEllipse(QPointF(x, tip), thick * 0.9, thick * 0.9);
        }
    }
}

// ---- Ring ----

void RingLook::reset()
{
    m_heights.reset();
}

void RingLook::makeRay(const QColor& colour, bool dark)
{
    // Along: full to 40% of the way, then fading to nothing at the tip. Across: a core a third
    // as wide as the picture, in a halo a quarter as strong.
    m_ray = QImage(kRaySprite, kRaySprite / 8, QImage::Format_ARGB32_Premultiplied);
    const float strength = dark ? 0.85F : 0.6F;
    for (int y = 0; y < m_ray.height(); ++y) {
        auto* row = reinterpret_cast<QRgb*>(m_ray.scanLine(y));
        const double across = std::abs(((y + 0.5) / m_ray.height()) - 0.5) * 2;
        const double core = across < 1.0 / kRayHalo ? 1.0 : 0.25 * (1 - across) / (1 - (1.0 / kRayHalo));
        for (int x = 0; x < kRaySprite; ++x) {
            const double t = (x + 0.5) / kRaySprite;
            const double fade = t < 0.4 ? 1.0 : 1 - ((t - 0.4) / 0.6);
            row[x] = premultiplied(255, static_cast<float>(colour.redF() * 255), static_cast<float>(colour.greenF() * 255),
                                   static_cast<float>(colour.blueF() * 255), strength * static_cast<float>(core * fade));
        }
    }
    m_rayColour = colour;
    m_rayDark = dark;
}

void RingLook::paint(QPainter& painter, const QRect& box, const VisualizerFrame& frame, double dt)
{
    const qsizetype count = frame.levels.size();
    const qsizetype spectrum = count > model::kRingWaveColumns ? count - model::kRingWaveColumns : 0;
    m_spectrum.resize(spectrum);
    std::copy_n(frame.levels.cbegin(), spectrum, m_spectrum.begin());
    const bool small = std::min(box.width(), box.height()) < kRingSmallBelow;
    const int marks = small ? kMarksSmall : kMarks;
    if (m_heights.size() != marks) {
        m_heights.reset();
    }
    const bool dark = coloursOf(painter).dark;
    if (m_hues.size() != marks || m_huesDark != dark) {
        m_hues.clear();
        for (int i = 0; i < marks; ++i) {
            const auto hue = static_cast<float>(kHueSpan * i / marks);
            m_hues << (dark ? QColor::fromHsvF(hue, 0.75F, 1.0F) : QColor::fromHsvF(hue, 0.85F, 0.78F));
        }
        m_huesDark = dark;
    }
    m_heights.listen(m_spectrum, dt);
    QList<float> targets(marks);
    for (int i = 0; i < marks; ++i) {
        targets[i] = spectrum > 0 ? m_heights.measured(levelOf(m_spectrum, i, marks)) : 0.0F;
    }
    m_heights.move(targets, dt, std::min(box.width(), box.height()));

    const double unit = std::min(box.width(), box.height()) / kRingUnits;
    if (unit <= 0) {
        return;
    }
    const QPointF centre = QRectF(box).center();
    const auto at = [&centre](double angle, double radius) {
        return centre + QPointF(radius * std::cos(angle), radius * std::sin(angle));
    };
    const double ring = (small ? kRingRadiusSmall : kRingRadius) * unit;
    const double rayReach = small ? kRayReachSmall : kRayReach;
    const double loopRadius = small ? kLoopRadiusSmall : kLoopRadius;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);

    // The rays: one soft picture of a ray, a bright core in a faint halo fading to its tip,
    // laid along each ray. Stroking them, a thin line over a wide faint one, took 10 ms a paint
    // full screen; the picture laid 128 times takes a fraction of it.
    const QColor accent = coloursOf(painter).accent;
    if (m_ray.isNull() || m_rayColour != accent || m_rayDark != dark) {
        makeRay(accent, dark);
    }
    const double rayWidth = kRayWidth * kRayHalo * unit;
    const QTransform base = painter.transform();
    // The picture's own edges are soft: smoothing its outline again only costs.
    painter.setRenderHint(QPainter::Antialiasing, false);
    for (int i = 0; i < marks; ++i) {
        const double lift = m_heights.at(i);
        if (lift < 0.01) {
            continue;
        }
        const double away = std::numbers::pi * (i + 0.5) / marks;
        const double length = (2 + (rayReach * lift)) * unit;
        for (const double side : {-1.0, 1.0}) {
            const double angle = (std::numbers::pi / 2) + (side * away);
            QTransform along = base;
            along.translate(centre.x(), centre.y());
            along.rotateRadians(angle);
            painter.setTransform(along);
            painter.drawImage(QRectF(ring + (kRayFrom * unit), -rayWidth / 2, length, rayWidth), m_ray);
        }
    }
    painter.setTransform(base);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
    painter.setRenderHint(QPainter::Antialiasing);

    // The loop: the wave round the inside, smooth, its colour changing round it.
    if (count > spectrum && count - spectrum >= 3) {
        const qsizetype waves = count - spectrum;
        QPolygonF points;
        points.reserve(waves);
        for (qsizetype i = 0; i < waves; ++i) {
            const double swing = (static_cast<double>(clamped(frame.levels.at(spectrum + i))) - 0.5) * 2.0;
            const double angle = (-std::numbers::pi / 2) + (2 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(waves));
            points << at(angle, (loopRadius + (kLoopSwing * swing)) * unit);
        }
        QPainterPath loop((points.constLast() + points.constFirst()) / 2);
        for (qsizetype i = 0; i < waves; ++i) {
            loop.quadTo(points.at(i), (points.at(i) + points.at((i + 1) % waves)) / 2);
        }
        const double reach = loopRadius * unit;
        QLinearGradient round(centre - QPointF(reach, reach), centre + QPointF(reach, reach));
        round.setColorAt(0, dark ? QColor::fromHsvF(280.0F / 360, 0.75F, 1.0F) : QColor::fromHsvF(280.0F / 360, 0.85F, 0.78F));
        round.setColorAt(0.5, dark ? QColor::fromHsvF(150.0F / 360, 0.75F, 1.0F) : QColor::fromHsvF(150.0F / 360, 0.85F, 0.7F));
        round.setColorAt(1, dark ? QColor::fromHsvF(210.0F / 360, 0.75F, 1.0F) : QColor::fromHsvF(210.0F / 360, 0.85F, 0.78F));
        // Hairlines, as the Wave look draws: flattened once, then two close together, which the
        // painter draws far quicker than one wide line.
        const QList<QPolygonF> parts = loop.toSubpathPolygons();
        QPen hair(QBrush(round), 0);
        hair.setCosmetic(true);
        painter.setPen(hair);
        painter.setBrush(Qt::NoBrush);
        const qreal px = 1.0 / (painter.device() != nullptr ? painter.device()->devicePixelRatioF() : 1.0);
        const qreal line = std::max(px, (kLoopWidth * unit / 2) - px);
        for (const QPolygonF& part : parts) {
            painter.drawPolyline(part);
            painter.drawPolyline(part.translated(line / 2, line / 2));
        }
    }

    // The marks on the circle, in the rainbow, over the foot of the rays.
    QPen mark(Qt::NoBrush, std::max(1.5, kMarkWidth * unit), Qt::SolidLine, Qt::RoundCap);
    for (int i = 0; i < marks; ++i) {
        const double reach = (kMarkLeast + (kMarkReach * static_cast<double>(m_heights.at(i)))) * unit;
        mark.setColor(m_hues.at(i));
        painter.setPen(mark);
        const double away = std::numbers::pi * (i + 0.5) / marks;
        for (const double side : {-1.0, 1.0}) {
            const double angle = (std::numbers::pi / 2) + (side * away);
            painter.drawLine(at(angle, ring - reach), at(angle, ring + reach));
        }
    }
    painter.restore();
}

// ---- Lights ----

namespace {

/// A lamp's four colours, from the bottom of a column: green, amber, orange, red.
constexpr std::array<double, 4> kLampHues{128, 48, 30, 352};

QColor hsl(double hue, double saturation, double lightness, double alpha = 1)
{
    return QColor::fromHslF(static_cast<float>(std::fmod(hue, 360.0) / 360.0), static_cast<float>(saturation),
                            static_cast<float>(lightness), static_cast<float>(alpha));
}

/// How much of a dark lamp shows at this row from the bottom: all of it low in the column, then
/// less and less, smoothly, up to the top row.
double unlitStrength(int row, int rows)
{
    const double at = rows > 1 ? static_cast<double>(row) / (rows - 1) : 0.0;
    if (at <= kUnlitFadeFrom) {
        return 1.0;
    }
    const double t = (at - kUnlitFadeFrom) / (1.0 - kUnlitFadeFrom);
    const double eased = t * t * (3 - (2 * t));
    return 1.0 - ((1.0 - kUnlitTopLeft) * eased);
}

/// Which colour the light at this row from the bottom has, in a column this many high: red at
/// the top, then orange, amber, and green for the rest, as the mock counts them.
int lampColour(int row, int rows)
{
    const int red = std::max(1, static_cast<int>(std::lround(rows * 0.17)));
    const int orange = std::max(1, static_cast<int>(std::lround(rows * 0.15)));
    const int amber = std::max(1, static_cast<int>(std::lround(rows * 0.2)));
    const int fromTop = rows - 1 - row;
    return fromTop < red ? 3 : fromTop < red + orange ? 2 : fromTop < red + orange + amber ? 1 : 0;
}

} // namespace

void LightsLook::reset()
{
    m_heights.reset();
}

QRect LightsLook::roomFor(const QRect& box)
{
    // The glow round the outer lamps stays inside the box: the lamps are laid in from its edges
    // by as much as it reaches past their cells.
    const double spill = std::max(0.0, (static_cast<double>(box.width()) / kColumns) * ((kLamp * (0.5 + kLampGlow)) - 0.5));
    const int in = static_cast<int>(std::ceil(spill));
    return box.adjusted(in, in, -in, -in);
}

int LightsLook::rowsFor(const QSize& box)
{
    const double cell = static_cast<double>(box.width()) / kColumns;
    if (cell <= 0) {
        return kLeastRows;
    }
    return std::clamp(static_cast<int>(box.height() / cell), kLeastRows, kMostRows);
}

void LightsLook::makeLamps(int side, qreal ratio, bool dark)
{
    m_lampSide = side;
    m_lampRatio = ratio;
    m_lampsDark = dark;
    m_lit.clear();
    m_unlit.clear();
    // Made in the screen's own pixels, so each is laid without scaling.
    const auto big = static_cast<int>(std::lround(side * ratio));
    const int glow = static_cast<int>(std::ceil(big * kLampGlow));
    for (const double hue : kLampHues) {
        const QPointF shine(big * 0.4, big * 0.35);
        const QRectF lamp(glow, glow, big, big);

        QImage lit(big + (2 * glow), big + (2 * glow), QImage::Format_ARGB32_Premultiplied);
        lit.fill(Qt::transparent);
        QPainter p(&lit);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        // The glow round it, as the mock's shadow: strongest at the lamp's edge.
        QRadialGradient halo(lamp.center(), (big / 2.0) + glow);
        const QColor glowColour = dark ? hsl(hue, 0.95, 0.55, 0.55) : hsl(hue, 0.95, 0.45, 0.45);
        QColor none = glowColour;
        none.setAlphaF(0);
        const double edge = (big / 2.0) / ((big / 2.0) + glow);
        halo.setColorAt(0, glowColour);
        halo.setColorAt(edge, glowColour);
        halo.setColorAt(1, none);
        p.setBrush(halo);
        p.drawEllipse(lit.rect());
        QRadialGradient body(lamp.topLeft() + shine, big * 0.75);
        if (dark) {
            body.setColorAt(0, hsl(hue, 1.0, 0.88));
            body.setColorAt(0.55, hsl(hue, 0.98, 0.58));
            body.setColorAt(1, hsl(hue, 0.95, 0.46));
        } else {
            body.setColorAt(0, hsl(hue, 1.0, 0.72));
            body.setColorAt(0.55, hsl(hue, 0.95, 0.48));
            body.setColorAt(1, hsl(hue, 0.9, 0.4));
        }
        p.setBrush(body);
        p.drawEllipse(lamp);
        p.end();
        m_lit << lit;

        QImage unlit(big, big, QImage::Format_ARGB32_Premultiplied);
        unlit.fill(Qt::transparent);
        QPainter q(&unlit);
        q.setRenderHint(QPainter::Antialiasing);
        q.setPen(Qt::NoPen);
        QRadialGradient off(shine, big * 0.75);
        if (dark) {
            off.setColorAt(0, hsl(hue, 0.45, 0.22));
            off.setColorAt(0.7, hsl(hue, 0.55, 0.11));
        } else {
            off.setColorAt(0, hsl(hue, 0.2, 0.95));
            off.setColorAt(0.7, hsl(hue, 0.15, 0.88));
        }
        q.setBrush(off);
        q.drawEllipse(QRectF(0, 0, big, big));
        q.end();
        m_unlit << unlit;
    }
}

void LightsLook::paint(QPainter& painter, const QRect& box, const VisualizerFrame& frame, double dt)
{
    m_heights.listen(frame.levels, dt);
    QList<float> targets(kColumns);
    for (int i = 0; i < kColumns; ++i) {
        targets[i] = m_heights.measured(levelOf(frame.levels, i, kColumns));
    }
    m_heights.move(targets, dt, box.height());

    const QRect room = roomFor(box);
    if (room.width() < kColumns || room.height() < 1) {
        return;
    }
    const int rows = rowsFor(room.size());
    const double across = static_cast<double>(room.width()) / kColumns;
    const double high = std::min(across, static_cast<double>(room.height()) / rows);
    const int side = static_cast<int>(std::lround(std::min(across, high) * kLamp));
    if (side < 2) {
        return;
    }
    const bool dark = coloursOf(painter).dark;
    const qreal ratio = painter.device() != nullptr ? painter.device()->devicePixelRatioF() : 1.0;
    if (m_lit.isEmpty() || m_lampSide != side || m_lampsDark != dark || !qFuzzyCompare(m_lampRatio, ratio)) {
        makeLamps(side, ratio, dark);
    }
    const double glow = side * (static_cast<double>(m_lit.constFirst().width()) / m_unlit.constFirst().width() - 1) / 2;
    const double bottom = room.top() + room.height();
    painter.save();
    painter.setClipRect(box);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    // The dark lamps first, then the lit ones over them, so no dark lamp covers a glow.
    for (const bool lighting : {false, true}) {
        for (int i = 0; i < kColumns; ++i) {
            const double x = room.left() + ((i + 0.5) * across);
            const int lit = static_cast<int>(std::lround(static_cast<double>(m_heights.at(i)) * rows));
            for (int row = 0; row < rows; ++row) {
                if ((row < lit) != lighting) {
                    continue;
                }
                const double y = bottom - ((row + 0.5) * high);
                const double reach = (side / 2.0) + (lighting ? glow : 0.0);
                painter.setOpacity(lighting ? 1.0 : unlitStrength(row, rows));
                painter.drawImage(QRectF(x - reach, y - reach, 2 * reach, 2 * reach),
                                  (lighting ? m_lit : m_unlit).at(lampColour(row, rows)));
            }
        }
    }
    painter.restore();
}

// ---- Fade ----

namespace {

/// The foot of a fading bar, the share of its height that stays solid before it fades, how far
/// its upper part turns towards white at the most (dark theme), and the guide lines' strength.
constexpr float kFadeFoot = 0.8F;
constexpr double kFadeSolid = 0.6;
constexpr double kFadeLift = 0.4;
constexpr double kFadeLiftFrom = 0.45;
constexpr float kFadeLines = 0.16F;
constexpr int kFadeGap = 2;
/// Heights: every bar stands at least this share high while there is sound, the rest measured
/// against the loudest of the last seconds, never against less than kFadeLeastLoudest, so a
/// quiet station still fills most of the room, as the mock and the owner's video do.
constexpr float kFadeBase = 0.18F;
constexpr float kFadeLeastLoudest = 0.12F;

} // namespace

int FadeLook::countFor(int bars)
{
    return std::max(kFewest, static_cast<int>(std::lround(bars * kShare)));
}

void FadeLook::reset()
{
    m_heights.reset();
}

void FadeLook::paint(QPainter& painter, const QRect& box, const VisualizerFrame& frame, double dt)
{
    const int count = countFor(bars());
    m_heights.listen(frame.levels, dt, kFadeLeastLoudest);
    QList<float> targets(count);
    for (int i = 0; i < count; ++i) {
        const float level = clamped(levelOf(frame.levels, i, count));
        // The base share and the measured rest stay within the shared headroom.
        const float measured = m_heights.measured(level) / BarHeights::kHeadroom;
        targets[i] = level > 0 ? (kFadeBase + ((1 - kFadeBase) * measured)) * BarHeights::kHeadroom : kLeast;
    }
    m_heights.move(targets, dt, box.height());

    const int gap = scaled(kFadeGap);
    const double step = static_cast<double>(box.width() + gap) / count;
    if (step - gap < 1 || box.height() < 4) {
        return;
    }
    const QColor accent = coloursOf(painter).accent;
    const bool dark = coloursOf(painter).dark;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, false);
    // The lines behind, at each quarter of the height.
    QColor line = accent;
    line.setAlphaF(kFadeLines);
    const int bottom = box.top() + box.height();
    for (int quarter = 1; quarter < 4; ++quarter) {
        painter.fillRect(QRect(box.left(), bottom - (box.height() * quarter / 4), box.width(), 1), line);
    }
    QColor foot = accent;
    foot.setAlphaF(kFadeFoot);
    QColor clear = accent;
    clear.setAlphaF(0.0F);
    for (int i = 0; i < count; ++i) {
        const int left = box.left() + static_cast<int>(std::lround(i * step));
        const int width = std::max(1, box.left() + static_cast<int>(std::lround((i * step) + step - gap)) - left);
        const double share = m_heights.at(i);
        const int high = std::max(1, static_cast<int>(std::lround(share * box.height())));
        const QColor upper = dark ? mix(accent, color(Tone::White), std::max(0.0, share - kFadeLiftFrom) * kFadeLift / (1 - kFadeLiftFrom))
                                  : accent;
        QLinearGradient run(0, bottom, 0, bottom - high);
        run.setColorAt(0, foot);
        run.setColorAt(kFadeSolid, upper);
        run.setColorAt(1, clear);
        painter.fillRect(QRect(left, bottom - high, width, high), run);
    }
    painter.restore();
}

} // namespace radiobox::ui::player
