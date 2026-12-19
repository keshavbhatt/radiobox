#include "ui/player/visualizer_view.h"

#include "tk/ui/style.h"
#include "tk/ui/tokens.h"

#include <QEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <array>
#include <cmath>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobird::ui::player {

namespace {

// In px at the base text size, as the mocks draw the bars.
constexpr int kGap = 3;
constexpr int kCorner = 2;
constexpr int kWaveLine = 2;
/// The bars' foot: the app colour at this strength.
constexpr float kFoot = 0.22F;
/// A bar never quite vanishes, so silence still shows where the bars stand.
constexpr float kLeast = 0.03F;
/// Rows of the bars' colour run, stretched over each bar.
constexpr int kStripRows = 128;
// Mirror: a line every 2 px; how fast a line follows the sound up and down, per frame; how
// much of the accent tints the text colour; the faintest line; the share of the half height
// the tallest line reaches; where along a line its tip starts to fade; the glow beside a line.
constexpr int kMirrorStep = 2;
/// Mirror is laid on in pieces this wide.
constexpr int kPieceWidth = 48;
constexpr float kRise = 0.6F;
constexpr float kFall = 0.15F;
constexpr float kTint = 0.18F;
constexpr float kFaintest = 0.28F;
constexpr float kReach = 0.94F;
constexpr float kSoftFrom = 0.55F;
constexpr float kGlow = 0.3F;



} // namespace

VisualizerFeed::VisualizerFeed(model::PlayerTools& tools, QObject* parent)
    : QObject(parent)
    , m_tools(tools)
{
    connect(&tools, &model::PlayerTools::visualizerModeChanged, this, [this] {
        m_last.clear();
        refresh();
    });
    connect(&tools, &model::PlayerTools::levelsChanged, this, [this](const QList<float>& levels) { m_last = levels; });
}

VisualizerFeed::~VisualizerFeed()
{
    m_tools.setVisualizerRunning(false);
}

void VisualizerFeed::add(VisualizerView* view)
{
    m_views << view;
    refresh();
}

void VisualizerFeed::refresh()
{
    m_views.removeAll(nullptr);
    const bool wanted = std::any_of(m_views.cbegin(), m_views.cend(),
                                    [](const QPointer<VisualizerView>& v) { return v->wantsFrames(); });
    m_tools.setVisualizerRunning(wanted);
}

VisualizerView::VisualizerView(VisualizerFeed& feed, int bars, QWidget* parent)
    : QWidget(parent)
    , m_feed(feed)
    , m_bars(bars)
{
    setObjectName(u"visualizer"_s);
    setAccessibleName(tr("Visualizer"));
    setAttribute(Qt::WA_OpaquePaintEvent, false);
    connect(&feed.tools(), &model::PlayerTools::levelsChanged, this, &VisualizerView::setLevels);
    connect(&feed.tools(), &model::PlayerTools::visualizerModeChanged, this, [this] {
        m_levels.clear();
        m_smooth.clear();
        update();
    });
    feed.add(this);
}

VisualizerView::~VisualizerView() = default;

void VisualizerView::setBars(int bars)
{
    if (bars != m_bars) {
        m_bars = bars;
        update();
    }
}

bool VisualizerView::wantsFrames() const
{
    const QWidget* top = window();
    return isVisible() && !m_covered && top != nullptr && !top->isMinimized() &&
           m_feed.tools().visualizerMode() != model::VisualizerMode::Off;
}

void VisualizerView::setCovered(bool covered)
{
    m_covered = covered;
    if (!covered && m_feed.tools().visualizerMode() != model::VisualizerMode::Off) {
        m_levels = m_feed.last();
        update();
    }
    m_feed.refresh();
}

void VisualizerView::setLevels(const QList<float>& levels)
{
    if (!isVisible() || m_covered) {
        return;
    }
    showLevels(levels);
}

void VisualizerView::showLevels(const QList<float>& levels)
{
    m_levels = levels;
    if (m_feed.tools().visualizerMode() == model::VisualizerMode::Mirror) {
        if (m_smooth.size() != levels.size()) {
            m_smooth = levels;
        }
        for (qsizetype i = 0; i < levels.size(); ++i) {
            const float to = std::clamp(levels.at(i), 0.0F, 1.0F);
            float& at = m_smooth[i];
            at += (to - at) * (to > at ? kRise : kFall);
        }
    }
    update();
}

void VisualizerView::paintMirror(QPainter& painter)
{
    // The text colour on the page's ground, the accent only as a faint tint.
    const QColor text = tokens().text;
    const QColor accent = tokens().accent;
    const auto mix = [](int a, int b) {
        return static_cast<int>(std::lround((static_cast<float>(a) * (1 - kTint)) + (static_cast<float>(b) * kTint)));
    };
    const QColor ink(mix(text.red(), accent.red()), mix(text.green(), accent.green()), mix(text.blue(), accent.blue()));
    // A line, two pixels wide (the line and its glow), soft at both tips, made once for each
    // strength and stretched over every line. Tried and slower: working out each pixel into
    // one picture, one rectangle list per shade, lines kept by height.
    if (m_inkColour != ink || m_inks.front().isNull()) {
        m_inkColour = ink;
        for (size_t level = 0; level < m_inks.size(); ++level) {
            const float strength =
                kFaintest + ((1 - kFaintest) * static_cast<float>(level) / static_cast<float>(m_inks.size() - 1));
            QImage& strip = m_inks.at(level);
            strip = QImage(2, kStripRows, QImage::Format_ARGB32_Premultiplied);
            for (int y = 0; y < kStripRows; ++y) {
                // 0 at the middle, 1 at either tip.
                const float t = std::abs((2.0F * (static_cast<float>(y) + 0.5F) / kStripRows) - 1.0F);
                float fade = 1;
                if (t > kSoftFrom) {
                    const float u = (t - kSoftFrom) / (1 - kSoftFrom);
                    fade = 1 - (u * u * (3 - (2 * u)));
                }
                const int alpha = std::clamp(static_cast<int>(strength * fade * 255.0F), 0, 255);
                auto* row = reinterpret_cast<QRgb*>(strip.scanLine(y));
                row[0] = qPremultiply(qRgba(ink.red(), ink.green(), ink.blue(), alpha));
                row[1] = qPremultiply(
                    qRgba(ink.red(), ink.green(), ink.blue(), static_cast<int>(static_cast<float>(alpha) * kGlow)));
            }
        }
    }
    // The lines are written straight into a picture of the band they fill, which is laid on
    // in one go: one painter call a frame rather than one a line.
    const int lines = std::max(2, width() / kMirrorStep);
    const int middle = height() / 2;
    const float reach = static_cast<float>(std::max(1, middle - 1)) * kReach;
    const QList<float>& levels = m_smooth.isEmpty() ? m_levels : m_smooth;
    m_halves.resize(lines);
    m_strengths.resize(lines);
    int most = 1;
    for (int line = 0; line < lines; ++line) {
        float level = 0;
        if (!levels.isEmpty()) {
            const double at = static_cast<double>(line) * static_cast<double>(levels.size() - 1) / (lines - 1);
            const auto low = static_cast<qsizetype>(std::floor(at));
            const qsizetype high = std::min(low + 1, levels.size() - 1);
            const auto t = static_cast<float>(at - static_cast<double>(low));
            level = std::clamp((levels.at(low) * (1 - t)) + (levels.at(high) * t), 0.0F, 1.0F);
        }
        // Brighter the taller; never less than a thin flat line.
        m_halves[line] = std::clamp(static_cast<int>(std::lround(level * reach)), 1, std::max(1, middle));
        m_strengths[line] = static_cast<int>(std::lround(level * static_cast<float>(m_inks.size() - 1)));
        most = std::max(most, m_halves.at(line));
    }
    if (m_band.width() != width() || m_band.height() < 2 * most) {
        m_band = QImage(width(), std::max(2 * most, height()), QImage::Format_ARGB32_Premultiplied);
    }
    const auto stride = static_cast<qsizetype>(m_band.bytesPerLine() / static_cast<int>(sizeof(QRgb)));
    auto* pixels = reinterpret_cast<QRgb*>(m_band.bits());
    // In pieces a few dozen lines wide, each as tall as its own tallest line: what is laid on
    // follows the outline, not a box round the tallest line of all.
    const int perPiece = std::max(1, kPieceWidth / kMirrorStep);
    for (int first = 0; first < lines; first += perPiece) {
        const int last = std::min(lines, first + perPiece);
        const int left = first * kMirrorStep;
        const int right = std::min(width(), last * kMirrorStep);
        int tallest = 1;
        for (int line = first; line < last; ++line) {
            tallest = std::max(tallest, m_halves.at(line));
        }
        for (int y = most - tallest; y < most + tallest; ++y) {
            std::fill_n(pixels + (stride * y) + left, right - left, QRgb(0));
        }
        for (int line = first; line < last; ++line) {
            const int x = line * kMirrorStep;
            const int half = m_halves.at(line);
            const auto* strip =
                reinterpret_cast<const QRgb*>(m_inks.at(static_cast<size_t>(m_strengths.at(line))).constBits());
            // The strip runs tip to tip over kStripRows; this line takes it over 2 * half rows,
            // stepping through it in 16.16 fixed point.
            const int step = (kStripRows << 16) / (2 * half);
            const bool glow = x + 1 < right;
            QRgb* at = pixels + (stride * (most - half)) + x;
            for (int y = 0, from = 0; y < 2 * half; ++y, from += step, at += stride) {
                const int row = 2 * (from >> 16);
                at[0] = strip[row];
                if (glow) {
                    at[1] = strip[row + 1];
                }
            }
        }
        painter.drawImage(QPoint(left, middle - tallest), m_band,
                          QRect(left, most - tallest, right - left, 2 * tallest));
    }
}

float VisualizerView::levelAt(int bar) const
{
    if (m_levels.isEmpty()) {
        return 0;
    }
    if (m_levels.size() == 1 || m_bars <= 1) {
        return m_levels.constFirst();
    }
    // The levels' columns spread over the bars, the ones between drawn in proportion.
    const double at = static_cast<double>(bar) * static_cast<double>(m_levels.size() - 1) / (m_bars - 1);
    const auto low = static_cast<qsizetype>(std::floor(at));
    const qsizetype high = std::min(low + 1, m_levels.size() - 1);
    const auto t = static_cast<float>(at - static_cast<double>(low));
    return (m_levels.at(low) * (1 - t)) + (m_levels.at(high) * t);
}

void VisualizerView::paintEvent(QPaintEvent* /*event*/)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor accent = tokens().accent;
    if (m_feed.tools().visualizerMode() == model::VisualizerMode::Mirror) {
        paintMirror(p);
        return;
    }
    if (m_feed.tools().visualizerMode() == model::VisualizerMode::Wave) {
        QPainterPath wave;
        const int columns = std::max<int>(2, static_cast<int>(m_levels.size()));
        for (int i = 0; i < columns; ++i) {
            const qreal x = static_cast<qreal>(i) * width() / (columns - 1);
            const float level = m_levels.isEmpty() ? 0.5F : std::clamp(m_levels.at(i), 0.0F, 1.0F);
            const qreal y = (1.0 - static_cast<qreal>(level)) * height();
            if (i == 0) {
                wave.moveTo(x, y);
            } else {
                wave.lineTo(x, y);
            }
        }
        p.setPen(QPen(accent, scaled(kWaveLine), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(wave);
        return;
    }
    const int gap = scaled(kGap);
    const qreal bar = (width() - (static_cast<qreal>(gap) * (m_bars - 1))) / m_bars;
    if (bar <= 0) {
        return;
    }
    // Each bar runs from the faint foot to the full colour at its own top, as the mocks draw it:
    // one strip of that run, made once, is stretched over each bar, which costs far less than a
    // gradient filled thirty times a second.
    if (m_strip.isNull() || m_stripColour != accent) {
        QColor foot = accent;
        foot.setAlphaF(kFoot);
        m_strip = QImage(1, kStripRows, QImage::Format_ARGB32_Premultiplied);
        QPainter strip(&m_strip);
        strip.setCompositionMode(QPainter::CompositionMode_Source);
        QLinearGradient run(0, kStripRows, 0, 0);
        run.setColorAt(0, foot);
        run.setColorAt(1, accent);
        strip.fillRect(m_strip.rect(), run);
        m_stripColour = accent;
    }
    p.setRenderHint(QPainter::Antialiasing, false);
    const qreal corner = std::min<qreal>(scaled(kCorner), bar / 2);
    for (int i = 0; i < m_bars; ++i) {
        const float level = std::clamp(levelAt(i), kLeast, 1.0F);
        const qreal high = std::round(static_cast<qreal>(level) * height());
        const QRectF box(static_cast<qreal>(i) * (bar + gap), height() - high, bar, high);
        if (high <= corner) {
            p.drawImage(box, m_strip);
            continue;
        }
        // The top rounded by a step in from each side over the corner's height.
        const qreal cap = kStripRows * corner / high;
        p.drawImage(box.adjusted(0, corner, 0, 0), m_strip, QRectF(0, cap, 1, kStripRows - cap));
        p.drawImage(box.adjusted(corner / 2, 0, -corner / 2, -(high - corner)), m_strip, QRectF(0, 0, 1, cap));
    }
}

void VisualizerView::watchWindow()
{
    QWidget* top = window();
    if (top == m_window) {
        return;
    }
    if (m_window != nullptr) {
        m_window->removeEventFilter(this);
    }
    m_window = top;
    if (top != nullptr && top != this) {
        top->installEventFilter(this);
    }
}

void VisualizerView::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    watchWindow();
    if (m_feed.tools().visualizerMode() != model::VisualizerMode::Off) {
        m_levels = m_feed.last();
    }
    m_feed.refresh();
}

void VisualizerView::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    m_levels.clear();
    m_feed.refresh();
}

bool VisualizerView::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_window && event->type() == QEvent::WindowStateChange) {
        m_feed.refresh();
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace radiobird::ui::player
