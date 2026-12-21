#pragma once

#include "ui/model/station.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QImage>
#include <QAbstractSlider>
#include <QList>
#include <QWidget>

class QMenu;

namespace radiobox::ui {
class ArtFade;
}

namespace radiobox::ui::player {

/// The large picture of Now playing: the song's cover when there is one, else the song's tile,
/// or the station's own picture on a station that names no songs.
class NowArt : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(NowArt)

public:
    /// `side` in px at the base text size.
    explicit NowArt(int side, QWidget* parent = nullptr);
    ~NowArt() override;

    void setSide(int side);
    /// The song's cover (`songPicture`, once found), or the station's picture.
    void setArt(const model::Station& station, const model::Song& song, bool songPicture);
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    int m_side;
    model::Station m_station;
    QString m_cover;
    /// What is shown, and the fade to it when that changes.
    QString m_shown;
    ArtFade* m_fade;
    /// The cover read and scaled for the last paint, read again only when it or the size changes.
    QImage m_scaled;
    QString m_scaledFrom;
    QSize m_scaledFor;
};

/// A fact about the station with its icon before it, in small muted type: "Lyon, France".
QWidget* factLine(const QString& icon, const QString& text, QWidget* parent);

/// One band of the equalizer: a line standing up with the gain from its middle in the app colour
/// and a knob. Up and Down move it a dB, Page Up and Page Down three.
class BandSlider : public QAbstractSlider
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(BandSlider)

public:
    explicit BandSlider(QWidget* parent = nullptr);
    ~BandSlider() override;

    /// Drawn faint, as while the equalizer is off.
    void setQuiet(bool quiet);
    /// Shorter than drawn, in pixels taken off, when the window has no room for the panel.
    void setShortenedBy(int pixels);
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    [[nodiscard]] QRectF track() const;
    [[nodiscard]] int valueAt(qreal y) const;
    bool m_quiet = false;
    int m_shortenedBy = 0;
};

/// A day of the week the alarm may ring on: a pill, in the app colour while chosen.
class DayButton : public QAbstractButton
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(DayButton)

public:
    DayButton(const QString& shortName, const QString& name, QWidget* parent = nullptr);
    ~DayButton() override;

    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent* event) override;
};

/// The seven days, Monday first, each one a DayButton.
class DayPicker : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(DayPicker)

public:
    explicit DayPicker(QWidget* parent = nullptr);
    ~DayPicker() override;

    /// Bit (day - 1) for each ISO weekday chosen.
    [[nodiscard]] quint8 days() const;
    void setDays(quint8 days);
    [[nodiscard]] DayButton* day(int isoDay) const { return m_days.value(isoDay - 1); }

Q_SIGNALS:
    void daysChanged(quint8 days);

private:
    QList<DayButton*> m_days;
};

/// Makes a menu's box `px` wide at the base text size, its shadow outside that.
void setMenuBoxWidth(QMenu* menu, int px);
/// A line of help at the foot of a menu, under a hairline, wrapped to the menu's box width.
void addMenuNote(QMenu* menu, const QString& text);

} // namespace radiobox::ui::player
