#pragma once

#include "ui/model/player_tools.h"
#include "ui/player/visualizer_motion.h"

#include <QElapsedTimer>
#include <QList>
#include <QPointer>
#include <QTimer>
#include <QWidget>

#include <memory>

namespace radiobox::ui::player {

class VisualizerLook;
class VisualizerView;

/// Asks the player for frames only while a visualizer is on screen: shown, in a window that is
/// not minimised, and not switched off. Every view of one player shares one feed.
class VisualizerFeed : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(VisualizerFeed)

public:
    explicit VisualizerFeed(model::PlayerTools& tools, QObject* parent = nullptr);
    ~VisualizerFeed() override;

    void add(VisualizerView* view);
    /// Looks at every view again; they call it as they show, hide or their window changes.
    void refresh();
    [[nodiscard]] model::PlayerTools& tools() const { return m_tools; }
    /// The last frame, for a view that comes on screen between two.
    [[nodiscard]] const VisualizerFrame& last() const { return m_last; }

private:
    model::PlayerTools& m_tools;
    QList<QPointer<VisualizerView>> m_views;
    VisualizerFrame m_last;
};

/// The visualizer, in the look the listener chose (Bars, Wave, Mirror, Glow or Ring). The player's
/// frames come at their own rate; the view paints at the screen's rate while it is on screen
/// and something moves, moving smoothly from one frame to the next (VisualizerMotion), and
/// stops painting when it is hidden, covered, switched off or nothing moves any more.
class VisualizerView : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(VisualizerView)

public:
    /// `bars` across the width (72 in Now playing, 120 full screen), for the looks with bars.
    VisualizerView(VisualizerFeed& feed, int bars, QWidget* parent = nullptr);
    ~VisualizerView() override;

    void setBars(int bars);
    [[nodiscard]] int bars() const { return m_bars; }
    /// On screen, in a window that is not minimised, not covered and not switched off.
    [[nodiscard]] bool wantsFrames() const;
    /// Covered by another view (the full screen over Now playing): it asks for no frames.
    void setCovered(bool covered);
    /// The newest frame's numbers.
    [[nodiscard]] const QList<float>& levels() const { return m_levels; }
    /// Takes a frame whether shown or not, for tests and timing.
    void showLevels(const QList<float>& levels, const QList<QRgb>& colours = {});
    /// How many times it has painted, for checks of its rate, and the time its looks took to
    /// draw in all, in nanoseconds.
    [[nodiscard]] int paints() const { return m_paints; }
    [[nodiscard]] qint64 paintTime() const { return m_paintTime; }
    /// Painting at the screen's rate now.
    [[nodiscard]] bool isMoving() const { return m_tick.isActive(); }
    /// Paints a second while something moves.
    [[nodiscard]] int paintRate() const;

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void setLevels(const QList<float>& levels, const QList<QRgb>& colours);
    void lookChanged();
    void startMoving();
    void tick();
    void watchWindow();

    VisualizerFeed& m_feed;
    int m_bars;
    QList<float> m_levels;
    VisualizerMotion m_motion;
    std::unique_ptr<VisualizerLook> m_look;
    model::VisualizerMode m_lookMode = model::VisualizerMode::Off;
    QPointer<QWidget> m_window;
    bool m_covered = false;
    int m_paints = 0;
    qint64 m_paintTime = 0;
    QTimer m_tick;
    QElapsedTimer m_clock;
    qint64 m_lastPaint = -1;
};

} // namespace radiobox::ui::player
