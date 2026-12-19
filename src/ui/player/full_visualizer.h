#pragma once

#include "ui/model/playing_state.h"

#include <QTimer>
#include <QWidget>

class QVBoxLayout;
class QLabel;
class QPushButton;

namespace tk::ui {
class SegmentBox;
} // namespace tk::ui

namespace radiobird::ui {
class Line;
class StationArt;
namespace model {
class PlayerTools;
} // namespace model
} // namespace radiobird::ui

namespace radiobird::ui::player {

class VisualizerFeed;
class VisualizerView;

/// The visualizer full screen, over the whole window: Back and the choice at the top, the bars,
/// the song under them. After a few seconds without a move of the pointer, Back, the choice and
/// the pointer fade away; a move brings them back. Back, Esc and F11 leave.
class FullVisualizer : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FullVisualizer)

public:
    FullVisualizer(model::PlayerTools& tools, VisualizerFeed& feed, QWidget* parent);
    ~FullVisualizer() override;

    void setState(const model::PlayingState& state);
    /// Whether Back and the choice are hidden for the pointer at rest.
    [[nodiscard]] bool isAtRest() const { return m_rest; }
    /// Hides Back, the choice and the pointer, as after a while without a move.
    void rest();
    /// Brings them back and waits again.
    void wake();
    [[nodiscard]] QPushButton* backButton() const { return m_back; }
    [[nodiscard]] VisualizerView* view() const { return m_view; }
    [[nodiscard]] tk::ui::SegmentBox* choice() const { return m_choice; }

    static constexpr int kRestMs = 3000;

Q_SIGNALS:
    void leaveRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void fit();

    model::PlayerTools& m_tools;
    QWidget* m_top;
    QVBoxLayout* m_below = nullptr;
    QPushButton* m_back;
    QLabel* m_choiceLabel;
    tk::ui::SegmentBox* m_choice;
    VisualizerView* m_view;
    StationArt* m_art;
    Line* m_title;
    Line* m_sub;
    QTimer m_idle;
    bool m_rest = false;
};

} // namespace radiobird::ui::player
