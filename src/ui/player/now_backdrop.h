#pragma once

#include "ui/model/playing_state.h"

#include <QColor>
#include <QImage>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QWidget>

namespace radiobox::ui::player {

/// Now playing's cover colours (Settings, Appearance; on at first, owner 2026-12-21): the
/// colours of the song's cover, or of the station's picture when there is no cover, fill the
/// window's main side behind the top bar and the page, darkened toward the foot. The colours are
/// worked out once a picture, and the backdrop is painted once for each size of the window,
/// never for each frame.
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
    /// Shown while Now playing is, when the cover's colours are chosen.
    void setShown(bool shown);
    void setEnabled(bool enabled);
    [[nodiscard]] bool isEnabled() const { return m_enabled; }
    [[nodiscard]] bool isShown() const;
    /// The picture Now playing shows: the song's cover, or the station's own.
    void setArt(const model::Station& station, const model::Song& song, bool songPicture);
    [[nodiscard]] const Colours& colours() const { return m_colours; }
    /// The backdrop for a canvas of `size`, made again only when the size, the colours or the
    /// theme change. While the window is being resized (sizes coming in quick turns) the last
    /// one is given as it is, for the canvas to stretch, and the backdrop is made again once
    /// the size has stayed put for a moment: making it costs up to tens of milliseconds on a
    /// large screen, too much for each step of a drag (owner, 2026-12-21).
    [[nodiscard]] const QImage& picture(const QSize& size, qreal ratio);
    /// The last picture was given for another size, to be stretched while a resize goes on.
    [[nodiscard]] bool isResizing() const { return m_settle.isActive(); }

    /// The colours a picture gives.
    [[nodiscard]] static Colours coloursOf(const QImage& picture);

Q_SIGNALS:
    void changed();

private:
    QPointer<QWidget> m_canvas;
    bool m_shown = false;
    bool m_enabled = false;
    QString m_artFor;
    /// What was last given, to read again once the station's logo comes: until then the
    /// station's picture is its placeholder, in a hue of its own.
    model::Station m_station;
    model::Song m_song;
    bool m_songPicture = false;
    bool m_fromStation = false;
    bool m_againSoon = false;
    Colours m_colours;
    QImage m_picture;
    QSize m_pictureFor;
    qreal m_pictureRatio = 0;
    Colours m_pictureColours;
    QColor m_pictureGround;
    bool m_pictureDark = false;
    /// Runs while sizes keep changing; when it ends, the backdrop is made for the size reached.
    QTimer m_settle;
    /// The resize is over: the next picture is made for the size asked.
    bool m_settled = false;
    /// The last size asked for while resizing.
    QSize m_asked;
};

} // namespace radiobox::ui::player
