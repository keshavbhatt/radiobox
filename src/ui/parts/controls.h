#pragma once

#include "tk/ui/buttons.h"

#include <QAbstractButton>
#include <QAbstractSlider>

class QEvent;
class QToolButton;

namespace tk::ui {
class BusyRing;
} // namespace tk::ui

class QVariantAnimation;
class QWheelEvent;

namespace radiobox::ui {

/// The heart that keeps a station in Favourites: a flat icon button, in the app colour while the
/// station is a favourite. Its tooltip says what a click does, with Ctrl+D.
QToolButton* heartButton(tk::ui::Size size = tk::ui::Size::Default, QWidget* parent = nullptr);
void setHeart(QToolButton* heart, bool favourite);
[[nodiscard]] bool isHeartOn(const QToolButton* heart);
/// The keys that open the menu of the part that has the keyboard: the Menu key, Shift+F10.
[[nodiscard]] bool isMenuKey(const QEvent* event);

/// Previous or Next favourite, in the playing bar and the small player. Its tooltip names the
/// station a click plays ("Next favourite: Jazz Cellar (Ctrl+Right)"); with no favourites kept it
/// is grey, and says why. `station` is empty when the step plays the station playing again.
void setFavouriteStep(QAbstractButton* button, bool next, int kept, const QString& station);

/// A flat icon button whose icon takes the app colour while what it controls is on (the
/// equalizer, the sleep timer).
void setLit(QAbstractButton* button, bool lit);

/// Shows or hides a part that gives way to another. Hidden or made grey with the keyboard in it,
/// a part would pass the keyboard to the next control in the window, as Tab does, and light that
/// control's focus ring far from where the user was: `heir` takes it first (its holder when the
/// heir is not shown). Show the heir before hiding the part.
void setShown(QWidget* part, bool shown, QWidget* heir);
void setUsable(QWidget* part, bool usable, QWidget* heir);

/// The round Play and Stop button of the playing bar and the small player. While the player waits
/// for sound a ring turns round it: the one place the bar says it is busy.
class PlayButton : public QAbstractButton
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(PlayButton)

public:
    /// `side` of the disc in px at the base text size: 44 in the bar, 36 in the small player.
    explicit PlayButton(int side, QWidget* parent = nullptr);
    ~PlayButton() override;

    /// Stop while sound is wanted, Play otherwise; `station` names what Play would play.
    void setStop(bool stop, const QString& station = {});
    [[nodiscard]] bool isStop() const { return m_stop; }
    void setWaiting(bool waiting);
    [[nodiscard]] bool isWaiting() const { return m_waiting; }

    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent* event) override;
    bool event(QEvent* event) override;

private:
    int m_side;
    bool m_stop = false;
    bool m_waiting = false;
    qreal m_turn = 0;
    /// Turns the ring with the screen's own frames, by the time passed, so it never stutters
    /// when a frame comes late (owner, 2026-12-20: the turning did not feel smooth).
    QVariantAnimation* m_spin;
};

/// A flat button with an icon and a time in the app colour, such as the sleep timer's time left:
/// it shows that what it controls is on, and a click opens the same choice again.
class TimeButton : public QAbstractButton
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(TimeButton)

public:
    TimeButton(const QString& glyph, QWidget* parent = nullptr);
    ~TimeButton() override;

    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent* event) override;
    bool event(QEvent* event) override;

private:
    [[nodiscard]] QFont digits() const;
    QString m_glyph;
};

/// A red dot and words in red, "Recording 04:12": what is being recorded and for how long.
class RecordingMark : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(RecordingMark)

public:
    explicit RecordingMark(QWidget* parent = nullptr);
    ~RecordingMark() override;

    void setText(const QString& text);
    [[nodiscard]] QString text() const { return m_text; }
    /// A turning ring in place of the dot: the recording waits for the station's sound.
    void setWaiting(bool waiting);
    [[nodiscard]] bool isWaiting() const { return m_waiting; }
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    [[nodiscard]] static QFont words();
    [[nodiscard]] int lead() const;
    QString m_text;
    bool m_waiting = false;
    tk::ui::BusyRing* m_ring = nullptr;
};

/// Whole notches of a wheel or touchpad turn, up positive: small turns are added up in `rest`
/// until they make one.
[[nodiscard]] int wheelNotches(const QWheelEvent* event, int& rest);

/// A line with a knob: the volume, and the loudness of one station. The wheel over it moves it
/// a step a notch.
class LineSlider : public QAbstractSlider
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(LineSlider)

public:
    /// `width` in px at the base text size.
    explicit LineSlider(int width, QWidget* parent = nullptr);
    ~LineSlider() override;

    /// Draws the line faint, as while the sound is off.
    void setQuiet(bool quiet);
    [[nodiscard]] bool isQuiet() const { return m_quiet; }
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    [[nodiscard]] int valueAt(qreal x) const;
    int m_wheelRest = 0;

    int m_width;
    bool m_quiet = false;
};

} // namespace radiobox::ui
