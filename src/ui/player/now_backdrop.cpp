#include "ui/player/now_backdrop.h"

#include "tk/ui/style.h"
#include "tk/ui/tokens.h"
#include "ui/parts/station_art.h"

#include <QImageReader>
#include <QLinearGradient>
#include <QPainter>
#include <QRadialGradient>

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace Qt::StringLiterals;

namespace radiobox::ui::player {

namespace {

/// The picture is read this small for its colours: enough for two hues, quick to read.
constexpr int kSample = 32;
/// Two hues closer than this are one: the second light then takes the hue beside it, as drawn.
constexpr qreal kSameHue = 0.03;
constexpr qreal kHueBeside = 50.0 / 360.0;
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
/// Where the middle stop of the ground over it is, from the top.
constexpr qreal kVeilMiddleAt = 0.55;

qreal hueOf(qreal x, qreal y)
{
    const qreal turn = std::atan2(y, x) / (2 * std::numbers::pi);
    return turn < 0 ? turn + 1 : turn;
}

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
    return m_shown && !m_canvas.isNull();
}

void NowBackdrop::setShown(bool shown)
{
    if (shown != m_shown) {
        m_shown = shown;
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
        QPainter p(&sample);
        paintStationArt(&p, QRectF(sample.rect()), station, 0, ArtLook{.letters = 0, .song = songPicture});
    }
    const Colours colours = coloursOf(sample);
    if (!(colours == m_colours)) {
        m_colours = colours;
        Q_EMIT changed();
    }
}

NowBackdrop::Colours NowBackdrop::coloursOf(const QImage& picture)
{
    // Hues averaged round the colour wheel, each pixel weighed by how colourful and how light it
    // is, so a grey or a dark corner says little; the left half gives the first, the right half
    // the second, as the lights stand in the backdrop.
    qreal leftX = 0;
    qreal leftY = 0;
    qreal leftWeight = 0;
    qreal rightX = 0;
    qreal rightY = 0;
    qreal rightWeight = 0;
    int counted = 0;
    const QImage straight = picture.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < straight.height(); ++y) {
        for (int x = 0; x < straight.width(); ++x) {
            const QColor c = straight.pixelColor(x, y);
            if (c.alpha() < 128) {
                continue;
            }
            ++counted;
            float hue = 0;
            float saturation = 0;
            float value = 0;
            c.getHsvF(&hue, &saturation, &value);
            if (hue < 0) {
                continue;
            }
            const qreal weight = static_cast<qreal>(saturation) * static_cast<qreal>(value);
            const qreal angle = static_cast<qreal>(hue) * 2 * std::numbers::pi;
            if (x < straight.width() / 2) {
                leftX += weight * std::cos(angle);
                leftY += weight * std::sin(angle);
                leftWeight += weight;
            } else {
                rightX += weight * std::cos(angle);
                rightY += weight * std::sin(angle);
                rightWeight += weight;
            }
        }
    }
    Colours out;
    if (counted == 0 || leftWeight + rightWeight <= 0) {
        return out;
    }
    out.colourful = std::clamp((leftWeight + rightWeight) / counted / kFullColour, 0.0, 1.0);
    const qreal all = hueOf(leftX + rightX, leftY + rightY);
    out.first = leftWeight > 0 ? hueOf(leftX, leftY) : all;
    out.second = rightWeight > 0 ? hueOf(rightX, rightY) : all;
    qreal apart = std::abs(out.first - out.second);
    apart = std::min(apart, 1 - apart);
    if (apart < kSameHue) {
        out.second = std::fmod(out.first + kHueBeside, 1.0);
    }
    return out;
}

const QImage& NowBackdrop::picture(const QSize& size, qreal ratio)
{
    const tk::ui::Tokens& t = tk::ui::tokens();
    const bool dark = tk::ui::isDark();
    if (size == m_pictureFor && qFuzzyCompare(ratio, m_pictureRatio) && m_colours == m_pictureColours &&
        t.bg == m_pictureGround && dark == m_pictureDark && !m_picture.isNull()) {
        return m_picture;
    }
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

BackdropVeil::BackdropVeil(NowBackdrop& backdrop, QWidget* parent)
    : QWidget(parent)
    , m_backdrop(backdrop)
{
    setObjectName(u"backdropVeil"_s);
    // Over the visualizer on purpose, as a sheet's scrim lies over a page.
    setProperty("floating", true);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    connect(&backdrop, &NowBackdrop::changed, this, qOverload<>(&QWidget::update));
}

BackdropVeil::~BackdropVeil() = default;

void BackdropVeil::setShowing(qreal strength, qreal whole)
{
    if (!qFuzzyCompare(strength, m_strength) || !qFuzzyCompare(whole, m_whole)) {
        m_strength = strength;
        m_whole = whole;
        update();
    }
}

void BackdropVeil::paintEvent(QPaintEvent* /*event*/)
{
    QWidget* canvas = m_backdrop.canvas();
    if (!m_backdrop.isShown() || canvas == nullptr || !canvas->isAncestorOf(this)) {
        return;
    }
    const qreal ratio = devicePixelRatioF();
    const QImage& picture = m_backdrop.picture(canvas->size(), ratio);
    const QRect at(mapTo(canvas, QPoint()), size());
    if (at != m_veilAt || picture.cacheKey() != m_veilFrom || !qFuzzyCompare(m_strength, m_veilStrength) ||
        !qFuzzyCompare(m_whole, m_veilWhole)) {
        m_veilAt = at;
        m_veilFrom = picture.cacheKey();
        m_veilStrength = m_strength;
        m_veilWhole = m_whole;
        // The backdrop where the veil lies, then see-through by as much as the visualizer
        // shows: all of it at the top, where the visualizer fades out, less toward the foot.
        const QRect device(QPointF(QPointF(at.topLeft()) * ratio).toPoint(), (QSizeF(at.size()) * ratio).toSize());
        m_veil = picture.copy(device).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        m_veil.setDevicePixelRatio(ratio);
        QPainter p(&m_veil);
        p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        QLinearGradient keep(0, 0, 0, height());
        QColor all = tk::ui::tokens().bg;
        all.setAlphaF(1);
        QColor part = all;
        part.setAlphaF(static_cast<float>(1 - m_strength));
        keep.setColorAt(0, all);
        keep.setColorAt(std::clamp(1 - m_whole, 0.0, 1.0), part);
        keep.setColorAt(1, part);
        p.fillRect(QRectF(QPointF(0, 0), QSizeF(size())), keep);
    }
    QPainter p(this);
    p.drawImage(QPoint(0, 0), m_veil);
}

} // namespace radiobox::ui::player
