#pragma once

#include "ui/model/playing_state.h"

#include <QWidget>

class QLabel;

class QAbstractButton;
class QHBoxLayout;
class QPushButton;
class QToolButton;

namespace tk::ui {
class IconTile;
} // namespace tk::ui

namespace radiobox::ui {

class Line;
class LineSlider;
class PlayButton;
class RecordingMark;
class StationArt;
class TimeButton;

/// The bar under every place: what plays (or played last), Play and Stop between the previous and
/// next favourite, and at the right recording, the sleep timer, the equalizer, the sound, the
/// small player and Now playing. It shows a PlayingState and asks for changes through signals.
class PlayingBar : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(PlayingBar)

public:
    explicit PlayingBar(QWidget* parent = nullptr);
    ~PlayingBar() override;

    void setState(const model::PlayingState& state, bool favourite);
    [[nodiscard]] const model::PlayingState& state() const { return m_state; }
    /// Below 1000 px of window: the volume line goes, the recording marks keep only their time.
    void setNarrow(bool narrow);
    /// Now playing is open: its button closes it.
    void setNowPlayingOpen(bool open);
    /// The equalizer is open: its button looks pressed, not lit, until it closes.
    void setEqualizerOpen(bool open);
    /// Previous and Next favourite name the station each plays, and are grey, with the reason,
    /// while there is none to step to (`kept` 0). A name is empty for the station playing.
    void setFavouriteSteps(int kept, const QString& previous, const QString& next);

    [[nodiscard]] PlayButton* playButton() const { return m_play; }
    [[nodiscard]] QToolButton* recordButton() const { return m_record; }
    [[nodiscard]] QAbstractButton* sleepButton() const;
    [[nodiscard]] QToolButton* equalizerButton() const { return m_equalizer; }
    [[nodiscard]] QToolButton* muteButton() const { return m_mute; }
    [[nodiscard]] LineSlider* volume() const { return m_volume; }
    [[nodiscard]] QToolButton* heart() const { return m_heart; }
    [[nodiscard]] QPushButton* tryAgain() const { return m_tryAgain; }
    [[nodiscard]] StationArt* art() const { return m_art; }
    [[nodiscard]] QToolButton* nowPlayingButton() const { return m_nowPlaying; }
    [[nodiscard]] Line* subLine() const { return m_sub; }

    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override;

Q_SIGNALS:
    void playOrStopRequested();
    void previousRequested();
    void nextRequested();
    void retryRequested();
    void favouriteToggled(bool favourite);
    void recordingToggled(bool recording);
    void sleepTimerRequested(QWidget* anchor);
    void equalizerRequested(QWidget* anchor);
    void mutedToggled(bool muted);
    void volumeChanged(int volume);
    void smallPlayerRequested();
    void nowPlayingRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    /// The wheel over the sound button changes the volume, as over the line beside it (and
    /// where the line has no room).
    bool eventFilter(QObject* watched, QEvent* event) override;
    /// A click on the bar where no control is (its background, the station's name) opens Now
    /// playing, or closes it, as the picture and the arrow at the end do.
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    /// A double click opens it once, not open and closed again.
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    void buildWho();
    void buildMid();
    void buildExt();
    void refresh();
    void place();

    model::PlayingState m_state;
    bool m_favourite = false;
    bool m_narrow = false;
    int m_wheelRest = 0;
    bool m_nowPlayingOpen = false;
    bool m_equalizerOpen = false;
    bool m_pressed = false;

    QWidget* m_who;
    tk::ui::IconTile* m_idleTile = nullptr;
    StationArt* m_art = nullptr;
    Line* m_name = nullptr;
    Line* m_sub = nullptr;
    QWidget* m_alert = nullptr;
    QToolButton* m_heart = nullptr;
    QPushButton* m_tryAgain = nullptr;

    QWidget* m_mid;
    PlayButton* m_play = nullptr;

    QWidget* m_ext;
    RecordingMark* m_recMark = nullptr;
    /// "Saving the recording...": a recording that stopped is still being written.
    QWidget* m_saving = nullptr;
    QLabel* m_savingWords = nullptr;
    QToolButton* m_record = nullptr;
    QToolButton* m_previous = nullptr;
    QToolButton* m_next = nullptr;
    QToolButton* m_sleep = nullptr;
    TimeButton* m_sleepOn = nullptr;
    QToolButton* m_equalizer = nullptr;
    QToolButton* m_mute = nullptr;
    LineSlider* m_volume = nullptr;
    QToolButton* m_nowPlaying = nullptr;
};

} // namespace radiobox::ui
