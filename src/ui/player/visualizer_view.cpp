#include "ui/player/visualizer_view.h"

#include "ui/player/visualizer_looks.h"

#include <QEvent>
#include <QPainter>
#include <QScreen>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace radiobox::ui::player {

namespace {

/// The paint rate follows the screen's, within these.
constexpr int kLeastRate = 60;
constexpr int kMostRate = 120;
/// The longest step a look takes at once, in seconds, after a pause in painting.
constexpr double kLongestStep = 0.1;

std::unique_ptr<VisualizerLook> lookFor(model::VisualizerMode mode)
{
    switch (mode) {
    case model::VisualizerMode::Bars:
        return std::make_unique<BarsLook>();
    case model::VisualizerMode::Wave:
        return std::make_unique<WaveLook>();
    case model::VisualizerMode::Mirror:
        return std::make_unique<MirrorLook>();
    case model::VisualizerMode::Glow:
        return std::make_unique<GlowLook>();
    case model::VisualizerMode::Ring:
        return std::make_unique<RingLook>();
    case model::VisualizerMode::Lights:
        return std::make_unique<LightsLook>();
    case model::VisualizerMode::Fade:
        return std::make_unique<FadeLook>();
    case model::VisualizerMode::Off:
        break;
    }
    return nullptr;
}

} // namespace

VisualizerFeed::VisualizerFeed(model::PlayerTools& tools, QObject* parent)
    : QObject(parent)
    , m_tools(tools)
{
    connect(&tools, &model::PlayerTools::visualizerModeChanged, this, [this] {
        m_last = {};
        refresh();
    });
    connect(&tools, &model::PlayerTools::levelsChanged, this,
            [this](const QList<float>& levels, const QList<QRgb>& colours) {
                m_last = {.levels = levels, .colours = colours};
            });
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
    m_clock.start();
    m_tick.setTimerType(Qt::PreciseTimer);
    connect(&m_tick, &QTimer::timeout, this, &VisualizerView::tick);
    connect(&feed.tools(), &model::PlayerTools::levelsChanged, this, &VisualizerView::setLevels);
    connect(&feed.tools(), &model::PlayerTools::visualizerModeChanged, this, &VisualizerView::lookChanged);
    lookChanged();
    feed.add(this);
}

VisualizerView::~VisualizerView() = default;

void VisualizerView::setBars(int bars)
{
    if (bars != m_bars) {
        m_bars = bars;
        if (m_look != nullptr) {
            m_look->setBars(bars);
        }
        update();
    }
}

void VisualizerView::lookChanged()
{
    const model::VisualizerMode mode = m_feed.tools().visualizerMode();
    m_levels.clear();
    m_motion.clear();
    if (mode != m_lookMode || m_look == nullptr) {
        m_lookMode = mode;
        m_look = lookFor(mode);
    }
    if (m_look != nullptr) {
        m_look->reset();
        m_look->setBars(m_bars);
    } else {
        m_tick.stop();
    }
    update();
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
    if (covered) {
        m_tick.stop();
    } else if (m_feed.tools().visualizerMode() != model::VisualizerMode::Off) {
        showLevels(m_feed.last().levels, m_feed.last().colours);
    }
    m_feed.refresh();
}

void VisualizerView::setLevels(const QList<float>& levels, const QList<QRgb>& colours)
{
    if (!isVisible() || m_covered) {
        return;
    }
    showLevels(levels, colours);
}

void VisualizerView::showLevels(const QList<float>& levels, const QList<QRgb>& colours)
{
    // The same numbers again (silence, or a stream that stopped) start nothing moving.
    if (levels == m_levels && !m_motion.isEmpty()) {
        return;
    }
    m_levels = levels;
    m_motion.push(levels, colours, m_clock.nsecsElapsed());
    startMoving();
    // While it moves, the tick paints; a paint for each frame too would be twice the work.
    if (!m_tick.isActive()) {
        update();
    }
}

int VisualizerView::paintRate() const
{
    const QScreen* shown = screen();
    const qreal rate = shown != nullptr ? shown->refreshRate() : kLeastRate;
    return std::clamp(static_cast<int>(std::lround(rate)), kLeastRate, kMostRate);
}

void VisualizerView::startMoving()
{
    if (m_look != nullptr && !m_tick.isActive() && isVisible() && !m_covered) {
        // Whole milliseconds, rounded down, so it is never slower than the screen.
        m_tick.start(1000 / paintRate());
    }
}

void VisualizerView::tick()
{
    if (!wantsFrames()) {
        m_tick.stop();
        return;
    }
    update();
}

void VisualizerView::paintEvent(QPaintEvent* /*event*/)
{
    ++m_paints;
    const qint64 now = m_clock.nsecsElapsed();
    const double dt = m_lastPaint < 0 ? 1.0 / kLeastRate
                                      : std::clamp(static_cast<double>(now - m_lastPaint) / 1e9, 0.0, kLongestStep);
    m_lastPaint = now;
    if (m_look == nullptr) {
        return;
    }
    QPainter painter(this);
    m_look->paint(painter, rect(), m_motion.at(now), dt);
    m_paintTime += m_clock.nsecsElapsed() - now;
    // Nothing on its way and nothing settling: no more paints until a frame brings a change.
    if (!m_motion.isMoving(now) && m_look->isSettled()) {
        m_tick.stop();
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
        showLevels(m_feed.last().levels, m_feed.last().colours);
    }
    m_feed.refresh();
}

void VisualizerView::hideEvent(QHideEvent* event)
{
    QWidget::hideEvent(event);
    m_tick.stop();
    m_levels.clear();
    m_motion.clear();
    if (m_look != nullptr) {
        m_look->reset();
    }
    m_feed.refresh();
}

bool VisualizerView::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_window && event->type() == QEvent::WindowStateChange) {
        m_feed.refresh();
        if (wantsFrames()) {
            startMoving();
        } else {
            m_tick.stop();
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace radiobox::ui::player
