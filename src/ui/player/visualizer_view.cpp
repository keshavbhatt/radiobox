#include "ui/player/visualizer_view.h"

#include "tk/ui/style.h"
#include "tk/ui/tokens.h"

#include <QEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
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
    m_levels = levels;
    update();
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
