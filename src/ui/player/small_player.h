#pragma once

#include "ui/model/playing_state.h"

#include <QWidget>

class QToolButton;

namespace radiobox::ui {
class Line;
class PlayButton;
class RecordingMark;
class StationArt;
} // namespace radiobox::ui

namespace radiobox::ui::player {

/// The small player: a window of its own that stays over the others, with what plays, a recording
/// and its Stop while one runs, the heart, the previous and next favourite and Play or Stop. Back to the full window, or closing it,
/// brings the main window back.
class SmallPlayer : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(SmallPlayer)

public:
    explicit SmallPlayer(QWidget* parent = nullptr);
    ~SmallPlayer() override;

    void setState(const model::PlayingState& state, bool favourite);
    /// Previous and Next favourite name the station each plays; grey with none kept.
    void setFavouriteSteps(int kept, const QString& previous, const QString& next);
    [[nodiscard]] const model::PlayingState& state() const { return m_state; }
    [[nodiscard]] PlayButton* playButton() const { return m_play; }
    [[nodiscard]] QToolButton* heart() const { return m_heart; }
    [[nodiscard]] QToolButton* backButton() const { return m_back; }
    [[nodiscard]] Line* subLine() const { return m_sub; }
    [[nodiscard]] RecordingMark* recordingMark() const { return m_recMark; }
    [[nodiscard]] QToolButton* stopRecordingButton() const { return m_stopRecording; }

Q_SIGNALS:
    void playOrStopRequested();
    void previousRequested();
    void nextRequested();
    void favouriteToggled(bool favourite);
    void stopRecordingRequested();
    /// Back to the full window, or the window was closed.
    void backRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void fit();

    model::PlayingState m_state;
    StationArt* m_art;
    Line* m_name;
    Line* m_sub;
    RecordingMark* m_recMark;
    QToolButton* m_stopRecording;
    QToolButton* m_heart;
    PlayButton* m_play;
    QToolButton* m_back;
    QToolButton* m_previous = nullptr;
    QToolButton* m_next = nullptr;
};

} // namespace radiobox::ui::player
