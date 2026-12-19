#include "ui/parts/station_art.h"

#include "tk/ui/icons.h"
#include "tk/ui/style.h"
#include "ui/parts/text_lines.h"

#include <QApplication>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QRadialGradient>
#include <QRegularExpression>
#include <QSet>
#include <QThreadPool>
#include <QWidget>

#include <cmath>
#include <numbers>

using namespace Qt::StringLiterals;

namespace radiobird::ui {

namespace {

constexpr int kHues = 360;
// The tile: a gradient across it from the hue to a darker, shifted one, as the mocks draw it.
constexpr qreal kTileAngle = 140.0;
constexpr int kTileShift = 38;
constexpr qreal kTileFrom[] = {0.64, 0.46};
constexpr qreal kTileTo[] = {0.58, 0.22};
// A song's picture: a round light near its top left corner.
constexpr int kSongShift = 50;
constexpr qreal kSongFrom[] = {0.60, 0.56};
constexpr qreal kSongTo[] = {0.55, 0.18};
constexpr qreal kSongLightX = 0.30;
constexpr qreal kSongLightY = 0.25;
constexpr qreal kSongGlyph = 0.34;
constexpr qreal kSongGlyphOpacity = 0.9;
// The letters take this share of the side.
constexpr qreal kLetters = 0.36;
constexpr qreal kLetterSpacing = 98.0;
constexpr int kPillAlpha = 184;
constexpr int kButtonAlpha = 158;
constexpr int kShadowAlpha = 102;

/// Reads the pictures of stations away from the window's thread. A picture not read yet is
/// asked for and the station's tile shows meanwhile; once read, it is kept in the pixmap cache
/// (which has a bound of its own) and the windows paint again.
class LogoLoader : public QObject
{
public:
    static LogoLoader& instance()
    {
        static auto* loader = new LogoLoader(qApp);
        return *loader;
    }

    void ask(const QString& key, const QString& file, const QSize& pixels)
    {
        if (m_asked.contains(key)) {
            return;
        }
        m_asked.insert(key);
        QThreadPool::globalInstance()->start([this, key, file, pixels] {
            QImageReader reader(file);
            reader.setAutoTransform(true);
            QImage image = reader.read();
            if (!image.isNull()) {
                image = image.scaled(pixels, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            }
            QMetaObject::invokeMethod(this, [this, key, image] { take(key, image); }, Qt::QueuedConnection);
        });
    }

private:
    using QObject::QObject;

    void take(const QString& key, const QImage& image)
    {
        if (image.isNull()) {
            return;
        }
        QPixmapCache::insert(key, QPixmap::fromImage(image));
        // Read again when the cache lets it go.
        m_asked.remove(key);
        for (QWidget* window : QApplication::topLevelWidgets()) {
            if (window->isVisible()) {
                window->update();
            }
        }
    }

    QSet<QString> m_asked;
};

QPixmap logoPixmap(const QString& file, const QSizeF& size, qreal ratio)
{
    const QSize pixels = (size * ratio).toSize();
    const QString key = u"rb-logo:"_s + file + u':' + QString::number(pixels.width());
    QPixmap out;
    if (!QPixmapCache::find(key, &out)) {
        LogoLoader::instance().ask(key, file, pixels);
        return {};
    }
    out.setDevicePixelRatio(ratio);
    return out;
}

} // namespace

QColor hueColor(int hue, qreal saturation, qreal lightness)
{
    return QColor::fromHslF(static_cast<float>(((hue % kHues) + kHues) % kHues) / kHues, static_cast<float>(saturation),
                            static_cast<float>(lightness));
}

QLinearGradient cssGradient(const QRectF& box, qreal degrees)
{
    const qreal rad = degrees * std::numbers::pi / 180.0;
    const QPointF dir(std::sin(rad), -std::cos(rad));
    const qreal half = ((std::abs(box.width() * dir.x())) + std::abs(box.height() * dir.y())) / 2.0;
    return {box.center() - (dir * half), box.center() + (dir * half)};
}

namespace onPicture {

QColor pill()
{
    QColor c(Qt::black);
    c.setAlpha(kPillAlpha);
    return c;
}

QColor button()
{
    QColor c(Qt::black);
    c.setAlpha(kButtonAlpha);
    return c;
}

QColor shadow()
{
    QColor c(Qt::black);
    c.setAlpha(kShadowAlpha);
    return c;
}

} // namespace onPicture

QString initialsOf(const QString& name)
{
    static const QRegularExpression kNotLetters(u"[^A-Za-z0-9 ]"_s);
    static const QRegularExpression kQuietWords(u"^(fm|radio|del)$"_s, QRegularExpression::CaseInsensitiveOption);
    QString out;
    const QStringList words = QString(name).remove(kNotLetters).split(u' ', Qt::SkipEmptyParts);
    for (const QString& word : words) {
        if (out.size() == 2) {
            break;
        }
        if (!kQuietWords.match(word).hasMatch()) {
            out += word.front().toUpper();
        }
    }
    if (out.isEmpty() && !name.trimmed().isEmpty()) {
        out = name.trimmed().front().toUpper();
    }
    return out;
}

int hueOf(const model::Station& station)
{
    if (station.hue >= 0) {
        return station.hue % kHues;
    }
    // FNV-1a over the name, so a station keeps its colour from one run and one version to the next.
    constexpr quint32 kBasis = 2166136261U;
    constexpr quint32 kPrime = 16777619U;
    quint32 h = kBasis;
    for (const QChar c : station.name) {
        h = (h ^ c.unicode()) * kPrime;
    }
    return static_cast<int>(h % kHues);
}

void paintStationArt(QPainter* painter, const QRectF& box, const model::Station& station, qreal corner,
                     const ArtLook& look)
{
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    QPainterPath shape;
    shape.addRoundedRect(box, corner, corner);
    painter->setClipPath(shape);
    const int hue = hueOf(station);
    const QPixmap logo = look.song || station.logoFile.isEmpty()
                             ? QPixmap()
                             : logoPixmap(station.logoFile, box.size(), painter->device()->devicePixelRatioF());
    if (!logo.isNull()) {
        painter->fillPath(shape, tk::ui::tokens().panel);
        const QSizeF shown = logo.deviceIndependentSize();
        painter->drawPixmap(QPointF(box.center().x() - (shown.width() / 2), box.center().y() - (shown.height() / 2)), logo);
    } else if (look.song) {
        QRadialGradient light(box.left() + (box.width() * kSongLightX), box.top() + (box.height() * kSongLightY),
                              std::hypot(box.width() * (1 - kSongLightX), box.height() * (1 - kSongLightY)));
        light.setColorAt(0, hueColor(hue, kSongFrom[0], kSongFrom[1]));
        light.setColorAt(1, hueColor(hue + kSongShift, kSongTo[0], kSongTo[1]));
        painter->fillPath(shape, light);
        const int glyph = qRound(box.width() * kSongGlyph);
        painter->setOpacity(kSongGlyphOpacity);
        painter->drawPixmap(QPointF(box.center().x() - (glyph / 2.0), box.center().y() - (glyph / 2.0)),
                            tk::ui::icons::pixmap(u"music"_s, tk::ui::color(tk::ui::Tone::White), glyph,
                                                  painter->device()->devicePixelRatioF()));
    } else {
        QLinearGradient tile = cssGradient(box, kTileAngle);
        tile.setColorAt(0, hueColor(hue, kTileFrom[0], kTileFrom[1]));
        tile.setColorAt(1, hueColor(hue + kTileShift, kTileTo[0], kTileTo[1]));
        painter->fillPath(shape, tile);
        QFont f = tk::ui::font(tk::ui::Role::Body);
        const qreal px = look.letters > 0 ? tk::ui::scaled(look.letters) : box.width() * kLetters;
        f.setPointSizeF(f.pointSizeF() * px / pixelSize(f));
        f.setWeight(QFont::Bold);
        f.setLetterSpacing(QFont::PercentageSpacing, kLetterSpacing);
        painter->setFont(f);
        painter->setPen(tk::ui::color(tk::ui::Tone::White));
        painter->drawText(box, Qt::AlignCenter, initialsOf(station.name));
    }
    painter->restore();
}

StationArt::StationArt(int side, QWidget* parent)
    : QWidget(parent)
    , m_side(side)
{
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

StationArt::~StationArt() = default;

void StationArt::setStation(const model::Station& station)
{
    m_station = station;
    update();
}

void StationArt::setSong(bool song)
{
    m_song = song;
    update();
}

void StationArt::setFaded(bool faded)
{
    m_faded = faded;
    update();
}

QSize StationArt::sizeHint() const
{
    const int side = tk::ui::scaled(m_side);
    return {side, side};
}

void StationArt::paintEvent(QPaintEvent* /*event*/)
{
    QPainter p(this);
    constexpr qreal kFaded = 0.5;
    p.setOpacity(m_faded ? kFaded : 1.0);
    const qreal side = std::min(width(), height());
    paintStationArt(&p, QRectF((width() - side) / 2, (height() - side) / 2, side, side), m_station,
                    tk::ui::scaled(8), ArtLook{.letters = 0, .song = m_song});
}

} // namespace radiobird::ui
