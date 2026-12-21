#pragma once

#include "ui/model/station.h"

#include <QColor>
#include <QImage>
#include <QPixmap>
#include <QLinearGradient>
#include <QWidget>

#include <optional>

class QPainter;
class QRectF;

namespace radiobox::ui::model {
class Logos;
}

namespace radiobox::ui {

class ArtFade;

/// Where stations' logos come from when the station list names an address for one; without it
/// only logo files on this computer show. At most a few are fetched at a time, the ones asked for
/// last first, and only while a part on the screen shows the station.
void setLogos(model::Logos* logos);

/// Colours drawn over a station's picture, the same in light and dark because the picture under
/// them is: the "Playing" pill and the round buttons on a card.
namespace onPicture {
[[nodiscard]] QColor pill();
[[nodiscard]] QColor button();
[[nodiscard]] QColor shadow();
} // namespace onPicture

/// A colour as CSS's hsl(): `hue` in degrees (any whole number), the others 0 to 1.
[[nodiscard]] QColor hueColor(int hue, qreal saturation, qreal lightness);
/// hueColor() made darker, its hue kept, until white words on it reach `ratio`:1.
[[nodiscard]] QColor groundColor(int hue, qreal saturation, qreal lightness, qreal ratio);
/// White words of body size on a tile (4.5:1), and a picture's large initials (3:1).
inline constexpr qreal kWordsOnGround = 4.5;
inline constexpr qreal kInitialsOnGround = 3.0;
/// The two ends of a CSS linear-gradient at `degrees` (0 points up, 90 right) across `box`.
[[nodiscard]] QLinearGradient cssGradient(const QRectF& box, qreal degrees);

/// One or two letters for a station's tile: "Jazz Cellar" is "JC", "Nordlys FM" is "N",
/// "बॉलीवुड गोल्ड" is "बॉ" (scripts without capitals give the first letter alone).
[[nodiscard]] QString initialsOf(const QString& name);
/// The hue of a station's tile: its own, or one worked out from its name, always the same.
[[nodiscard]] int hueOf(const model::Station& station);

/// What a logo shows where it meets its tile, worked out once from its pixels (when it is kept,
/// and on reading a logo file that does not say), so it is drawn to show in either theme.
struct LogoEdge
{
    /// Its edge is see-through: its own marks meet the tile's ground.
    bool cutOut = false;
    /// Of what meets the ground (a cut-out logo's marks, any other's edge), the share in per cent
    /// that is near white and near black.
    int light = 0;
    int dark = 0;

    [[nodiscard]] QString toText() const;
    [[nodiscard]] static std::optional<LogoEdge> fromText(const QString& text);
    bool operator==(const LogoEdge&) const = default;
};

/// The text a kept logo file carries its edge under.
inline constexpr QLatin1StringView kLogoEdgeKey{"Radiobox-Edge"};
[[nodiscard]] LogoEdge logoEdgeOf(const QImage& image);

/// What a logo is drawn on: the tile's ground; the same with a hairline round it, when the logo's
/// own edge is near the ground's colour (a white square on the light ground); or a plate of the
/// other theme's ground, when its marks are (a white logo cut out on the light ground, a black one
/// on the dark).
enum class LogoBacking : quint8 { Ground, Hairline, Plate };
[[nodiscard]] LogoBacking logoBacking(const LogoEdge& edge, bool dark);

/// The colours of a logo, for the soft light a logo too small for its tile is drawn on.
struct LogoColours
{
    /// Enough of it is colourful to take its hues; a grey, black or white logo is not.
    bool colourful = false;
    /// The hue covering the most of it, and the next one well apart (or near it, when it has one).
    int hue = 0;
    int second = 0;
    bool operator==(const LogoColours&) const = default;
};
[[nodiscard]] LogoColours logoColoursOf(const QImage& image);

/// A logo with fewer pixels than its tile shows is drawn sharp in the middle, at most twice its
/// own size and half the tile, on a soft light in its colours, never stretched to a blur. It
/// fills the tile when its longer side has at least this share of the tile's pixels: a logo of
/// half the tile is good enough to be drawn twice its size, and drawn in the middle it would be
/// smaller than it is (owner, 2026-12-21: a 192 px logo showed at 150 on Now playing).
inline constexpr qreal kLogoFillShare = 0.5;
/// The side in pixels a small logo is drawn at in a tile `tile` pixels wide; 0 when it fills the
/// tile.
[[nodiscard]] int framedLogoSide(const QSize& logo, int tile);

/// How a station's picture is drawn.
struct ArtLook
{
    /// The letters' size in px at the base text size; 0 for the share of the side the mocks use.
    qreal letters = 0;
    /// A song's picture: the music glyph on a round light, in place of the letters.
    bool song = false;
};

/// Says when a station's logo has come, fetched or read from its file, for a part that reads a
/// station's picture without showing it (the player's colour), which no logo repaints.
class LogoArrivals : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(LogoArrivals)

public:
    using QObject::QObject;
    ~LogoArrivals() override = default;

Q_SIGNALS:
    void arrived();
};

/// The one LogoArrivals of the app.
[[nodiscard]] LogoArrivals* logoArrivals();

/// A station's picture in `box`: its logo, or a gradient from its hue with its initials.
void paintStationArt(QPainter* painter, const QRectF& box, const model::Station& station, qreal corner,
                     const ArtLook& look = {});

/// A station's picture as a part of its own, `side` px square at the base text size: in rows
/// (40), the playing bar (48) and the sheets.
class StationArt : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(StationArt)

public:
    StationArt(int side, QWidget* parent = nullptr);
    ~StationArt() override;

    void setStation(const model::Station& station);
    /// What is playing: the song's cover when it has one, else the station's picture (never the
    /// made-up song picture); each change fades in.
    void setPlaying(const model::Station& station, const QString& cover);
    /// Draws the song's picture in place of the station's.
    void setSong(bool song);
    /// The song's cover, a picture file, drawn while the song's picture is shown; empty draws
    /// the made-up one.
    void setCover(const QString& file);
    /// Draws it at half strength, for a station that has not answered lately.
    void setFaded(bool faded);
    [[nodiscard]] QSize sizeHint() const override;
    [[nodiscard]] QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    int m_side;
    model::Station m_station;
    bool m_song = false;
    bool m_faded = false;
    QString m_cover;
    /// The cover read and scaled for the last paint, read again only when it or the size changes.
    QPixmap m_scaled;
    QString m_scaledFrom;
    QSize m_scaledFor;
    /// What setPlaying shows, and the fade to it.
    QString m_playing;
    ArtFade* m_fade = nullptr;
};

} // namespace radiobox::ui
