#pragma once

#include "ui/model/playing_state.h"

#include <QColor>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QWidget>

namespace radiobox::ui::player {

/// Now playing's backdrop (design "Backdrop", 2026-12-21): the colours of the song's cover, or of
/// the station's picture when there is no cover, fill the window's main side behind the top bar
/// and the page, darkened toward the foot. The colours are worked out once a picture, and the
/// backdrop is painted once for each size of the window, never for each frame.
class NowBackdrop : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(NowBackdrop)

public:
    /// What a picture gives the backdrop: two hues (0 to 1), from its left and its right, and how
    /// colourful it is (0 for a grey picture, which gives a grey backdrop).
    struct Colours
    {
        qreal first = 0;
        qreal second = 0;
        qreal colourful = 0;
        bool operator==(const Colours&) const = default;
    };

    explicit NowBackdrop(QObject* parent = nullptr);
    ~NowBackdrop() override;

    /// The widget the backdrop is painted on, behind the top bar and the pages.
    void setCanvas(QWidget* canvas);
    [[nodiscard]] QWidget* canvas() const;
    /// Shown while Now playing is.
    void setShown(bool shown);
    [[nodiscard]] bool isShown() const;
    /// The picture Now playing shows: the song's cover, or the station's own.
    void setArt(const model::Station& station, const model::Song& song, bool songPicture);
    [[nodiscard]] const Colours& colours() const { return m_colours; }
    /// The backdrop for a canvas of `size`, made again only when the size, the colours or the
    /// theme change.
    [[nodiscard]] const QImage& picture(const QSize& size, qreal ratio);

    /// The colours a picture gives.
    [[nodiscard]] static Colours coloursOf(const QImage& picture);

Q_SIGNALS:
    void changed();

private:
    QPointer<QWidget> m_canvas;
    bool m_shown = false;
    QString m_artFor;
    Colours m_colours;
    QImage m_picture;
    QSize m_pictureFor;
    qreal m_pictureRatio = 0;
    Colours m_pictureColours;
    QColor m_pictureGround;
    bool m_pictureDark = false;
};

/// Laid over the visualizer behind Now playing: the backdrop under it again, partly see-through,
/// so the visualizer shows dimmed and fades out toward its top, and the words over it stay
/// readable. One picture made for each place and size, drawn once a frame: no effect on the
/// visualizer itself.
class BackdropVeil : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(BackdropVeil)

public:
    BackdropVeil(NowBackdrop& backdrop, QWidget* parent = nullptr);
    ~BackdropVeil() override;

    /// How strongly the visualizer shows through at its foot (0 to 1), and the share of its
    /// height from the foot where it shows that strongly; above that it fades out to its top.
    void setShowing(qreal strength, qreal whole);
    [[nodiscard]] qreal strength() const { return m_strength; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    NowBackdrop& m_backdrop;
    qreal m_strength = 0.45;
    qreal m_whole = 0.4;
    QImage m_veil;
    QRect m_veilAt;
    qint64 m_veilFrom = 0;
    qreal m_veilStrength = -1;
    qreal m_veilWhole = -1;
};

} // namespace radiobox::ui::player
