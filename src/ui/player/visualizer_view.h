#pragma once

#include "ui/model/player_tools.h"

#include <QColor>
#include <QImage>
#include <QList>
#include <QPointer>
#include <QWidget>

#include <array>

namespace radiobird::ui::player {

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
    [[nodiscard]] const QList<float>& last() const { return m_last; }

private:
    model::PlayerTools& m_tools;
    QList<QPointer<VisualizerView>> m_views;
    QList<float> m_last;
};

/// The visualizer: bars in the app's colour, rising from the bottom, or the wave across the
/// middle, drawn from the player's levels as they come.
class VisualizerView : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(VisualizerView)

public:
    /// `bars` across the width (72 in Now playing, 120 full screen).
    VisualizerView(VisualizerFeed& feed, int bars, QWidget* parent = nullptr);
    ~VisualizerView() override;

    void setBars(int bars);
    [[nodiscard]] int bars() const { return m_bars; }
    /// On screen, in a window that is not minimised, not covered and not switched off.
    [[nodiscard]] bool wantsFrames() const;
    /// Covered by another view (the full screen over Now playing): it asks for no frames.
    void setCovered(bool covered);
    [[nodiscard]] const QList<float>& levels() const { return m_levels; }
    /// Takes a frame whether shown or not, for tests and timing.
    void showLevels(const QList<float>& levels);

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void setLevels(const QList<float>& levels);
    [[nodiscard]] float levelAt(int bar) const;
    /// The Mirror look: thin lines mirrored about the middle, one every two pixels, their
    /// heights from the spectrum smoothed in time (quick to rise, slower to fall).
    void paintMirror(QPainter& painter);
    void watchWindow();

    VisualizerFeed& m_feed;
    int m_bars;
    QList<float> m_levels;
    QPointer<QWidget> m_window;
    bool m_covered = false;
    QImage m_strip;
    QColor m_stripColour;
    QList<float> m_smooth;
    /// The Mirror's line at each of 16 strengths.
    std::array<QImage, 16> m_inks;
    QColor m_inkColour;
    QImage m_band;
    QList<int> m_halves;
    QList<int> m_strengths;
};

} // namespace radiobird::ui::player
