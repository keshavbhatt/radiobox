#include "ui/player/now_backdrop.h"

#include "tk/ui/style.h"
#include "tk/ui/tokens.h"
#include "ui/parts/picture_hue.h"
#include "ui/parts/station_art.h"

#include <QImageReader>
#include <QLinearGradient>
#include <QPainter>
#include <QRadialGradient>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace radiobox::ui::player {

namespace {

/// The picture is read at this side for its colours.
constexpr int kSample = kPictureHueSide;
/// A picture with one hue only: the second light takes the hue beside it, as drawn.
constexpr int kHueBeside = 50;
constexpr int kTurn = 360;
/// A picture whose colours weigh this much on average (saturation times value) is fully colourful.
constexpr qreal kFullColour = 0.4;

/// The backdrop as the sheet draws it (np-options.css, .npo-bg): a ground in the first hue, a
/// light of it at the top left and one of the second hue at the top right, then the window's own
/// ground over it all, more toward the foot. Saturation and lightness by theme.
struct Recipe
{
    qreal groundSat;
    qreal groundLight;
    qreal firstSat;
    qreal firstLight;
    qreal secondSat;
    qreal secondLight;
    /// The window's ground over it at the top, past the middle, and at the foot (1, all of it).
    qreal veilTop;
    qreal veilMiddle;
};

constexpr Recipe kDark{0.32, 0.13, 0.56, 0.44, 0.50, 0.30, 0.35, 0.72};
constexpr Recipe kLight{0.40, 0.95, 0.70, 0.82, 0.60, 0.87, 0.20, 0.60};
/// A resize is over when the size has not changed for this long.
constexpr int kSettleMs = 150;
/// Where the middle stop of the ground over it is, from the top.
constexpr qreal kVeilMiddleAt = 0.55;

QColor hsl(qreal hue, qreal saturation, qreal lightness)
{
    return QColor::fromHslF(static_cast<float>(hue), static_cast<float>(std::clamp(saturation, 0.0, 1.0)),
                            static_cast<float>(lightness));
}

/// A soft light of `colour` round `centre`, `radii` across, both as shares of `box`, gone at
/// `reach` of the way out.
void paintLight(QPainter& p, const QRectF& box, QPointF centre, QSizeF radii, const QColor& colour, qreal reach)
{
    QRadialGradient light(QPointF(0, 0), 1.0);
    QColor clear = colour;
    clear.setAlphaF(0);
    light.setColorAt(0, colour);
    light.setColorAt(reach, clear);
    light.setColorAt(1, clear);
    QBrush brush(light);
    QTransform place;
    place.translate(box.width() * centre.x(), box.height() * centre.y());
    place.scale(box.width() * radii.width(), box.height() * radii.height());
    brush.setTransform(place);
    p.fillRect(box, brush);
}

} // namespace

NowBackdrop::NowBackdrop(QObject* parent)
    : QObject(parent)
{
    m_settle.setSingleShot(true);
    m_settle.setInterval(kSettleMs);
    // The size has stayed put: the canvas paints again, and gets a backdrop made for it.
    connect(&m_settle, &QTimer::timeout, this, [this] {
        m_settled = true;
        Q_EMIT changed();
    });
    // The colours read from a station's picture before its logo came are the placeholder's
    // (owner, 2026-12-22: a green backdrop under Power POP's blue logo and the bars in its
    // colour). Many logos come at once while a list fills: read again once, after them.
    connect(logoArrivals(), &LogoArrivals::arrived, this, [this] {
        if (!m_fromStation || m_againSoon) {
            return;
        }
        m_againSoon = true;
        QMetaObject::invokeMethod(
            this,
            [this] {
                m_againSoon = false;
                if (m_fromStation) {
                    m_artFor.clear();
                    setArt(m_station, m_song, m_songPicture);
                }
            },
            Qt::QueuedConnection);
    });
}

NowBackdrop::~NowBackdrop() = default;

void NowBackdrop::setCanvas(QWidget* canvas)
{
    m_canvas = canvas;
    Q_EMIT changed();
}

QWidget* NowBackdrop::canvas() const
{
    return m_canvas.data();
}

bool NowBackdrop::isShown() const
{
    return m_shown && m_enabled && !m_canvas.isNull();
}

void NowBackdrop::setShown(bool shown)
{
    if (shown != m_shown) {
        m_shown = shown;
        Q_EMIT changed();
    }
}

void NowBackdrop::setEnabled(bool enabled)
{
    if (enabled != m_enabled) {
        m_enabled = enabled;
        Q_EMIT changed();
    }
}

void NowBackdrop::setArt(const model::Station& station, const model::Song& song, bool songPicture)
{
    // The player's state changes many times a second: the picture is read again only for
    // another one.
    const QString cover = songPicture ? song.coverFile : QString();
    const QString key = station.id + u'\n' + station.logoFile + u'\n' + cover + (songPicture ? u"s"_s : u"t"_s);
    if (key == m_artFor) {
        return;
    }
    m_artFor = key;
    m_station = station;
    m_song = song;
    m_songPicture = songPicture;
    m_fromStation = false;
    // Nothing playing: no picture to take colours from, a plain backdrop.
    if (!station.isValid()) {
        if (!(m_colours == Colours{})) {
            m_colours = {};
            Q_EMIT changed();
        }
        return;
    }
    QImage sample(kSample, kSample, QImage::Format_ARGB32_Premultiplied);
    sample.fill(Qt::transparent);
    bool read = false;
    if (!cover.isEmpty()) {
        QImageReader reader(cover);
        reader.setScaledSize(QSize(kSample, kSample));
        const QImage picture = reader.read();
        if (!picture.isNull()) {
            QPainter p(&sample);
            p.drawImage(sample.rect(), picture);
            read = true;
        }
    }
    if (!read) {
        m_fromStation = true;
        QPainter p(&sample);
        paintStationArt(&p, QRectF(sample.rect()), station, 0, ArtLook{.letters = 0, .song = false});
    }
    const Colours colours = coloursOf(sample);
    if (!(colours == m_colours)) {
        m_colours = colours;
        Q_EMIT changed();
    }
}

NowBackdrop::Colours NowBackdrop::coloursOf(const QImage& picture)
{
    // The formula the player's accent reads too (pictureHues), so the two always agree: the
    // first light in the picture's hue, the second in its second hue or the hue beside it.
    const PictureHues hues = pictureHues(picture);
    Colours out;
    if (!hues.first) {
        return out;
    }
    out.colourful = std::clamp(hues.colourful / kFullColour, 0.0, 1.0);
    const int first = *hues.first;
    const int second = hues.second.value_or((first + kHueBeside) % kTurn);
    out.first = first / static_cast<qreal>(kTurn);
    out.second = second / static_cast<qreal>(kTurn);
    return out;
}

const QImage& NowBackdrop::picture(const QSize& size, qreal ratio)
{
    const tk::ui::Tokens& t = tk::ui::tokens();
    const bool dark = tk::ui::isDark();
    const bool same = m_colours == m_pictureColours && t.bg == m_pictureGround && dark == m_pictureDark;
    if (size == m_pictureFor && qFuzzyCompare(ratio, m_pictureRatio) && same && !m_picture.isNull()) {
        return m_picture;
    }
    // Only the size changed: while it keeps changing, the last backdrop serves, stretched.
    if (same && !m_picture.isNull() && qFuzzyCompare(ratio, m_pictureRatio) && !m_settled) {
        // Only a new size starts the wait again: the visualizer's frames ask for the same one
        // many times a second, and must not hold the backdrop back while it plays.
        if (size != m_asked || !m_settle.isActive()) {
            m_asked = size;
            m_settle.start();
        }
        return m_picture;
    }
    m_settle.stop();
    m_settled = false;
    m_pictureFor = size;
    m_pictureRatio = ratio;
    m_pictureColours = m_colours;
    m_pictureGround = t.bg;
    m_pictureDark = dark;
    const QSize device = (QSizeF(size) * ratio).toSize();
    QImage out(std::max(1, device.width()), std::max(1, device.height()), QImage::Format_RGB32);
    out.setDevicePixelRatio(ratio);
    {
        const Recipe& r = dark ? kDark : kLight;
        const qreal colour = m_colours.colourful;
        QPainter p(&out);
        const QRectF box(QPointF(0, 0), QSizeF(size));
        p.fillRect(box, hsl(m_colours.first, r.groundSat * colour, r.groundLight));
        paintLight(p, box, QPointF(0.92, 0.18), QSizeF(0.8, 0.7),
                   hsl(m_colours.second, r.secondSat * colour, r.secondLight), 0.72);
        paintLight(p, box, QPointF(0.15, 0.0), QSizeF(1.1, 0.8), hsl(m_colours.first, r.firstSat * colour, r.firstLight),
                   0.7);
        // Darkened toward the foot: the window's ground, more of it lower down, all of it at the
        // foot, where the playing bar stands.
        QLinearGradient foot(0, 0, 0, box.height());
        QColor top = t.bg;
        top.setAlphaF(static_cast<float>(r.veilTop));
        QColor middle = t.bg;
        middle.setAlphaF(static_cast<float>(r.veilMiddle));
        foot.setColorAt(0, top);
        foot.setColorAt(kVeilMiddleAt, middle);
        foot.setColorAt(1, t.bg);
        p.fillRect(box, foot);
    }
    m_picture = out;
    return m_picture;
}

} // namespace radiobox::ui::player
