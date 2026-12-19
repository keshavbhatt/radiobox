#include "ui/parts/station_art.h"

#include "tk/ui/icons.h"
#include "tk/ui/style.h"
#include "tk/ui/tokens.h"
#include "ui/model/sources.h"
#include "ui/parts/text_lines.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QPixmapCache>
#include <QPointer>
#include <QRadialGradient>
#include <QRegularExpression>
#include <QSet>
#include <QTextBoundaryFinder>
#include <QThreadPool>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace Qt::StringLiterals;

namespace radiobox::ui {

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

/// What a part paints the logo of: the address it wants, so a fetch nothing on the screen still
/// wants can stop.
constexpr char kWantsLogo[] = "rbWantsLogo";
/// Logos fetched at once, and how often the fetches are checked against what is on the screen.
constexpr int kFetchesAtOnce = 4;
constexpr int kSweepMs = 400;
/// A fetch that has not answered in this time (a server that is slow or does not answer) stops
/// holding its place, so the logos after it are not kept waiting; at most this many are open.
constexpr int kSlowMs = 1500;
constexpr int kMostOpen = 16;
/// How far from square a logo may be and still fill its tile, cut at the sides.
constexpr qreal kSquareEnough = 1.25;
/// A logo's edge is read on a copy this many pixels on its longer side, in a ring this share of
/// the shorter side wide. A pixel half see-through or more is not the logo's.
constexpr int kEdgeSide = 64;
constexpr int kEdgeRing = 16;
constexpr int kSeeThrough = 128;
/// Near white and near black, as relative luminance: within about 1.3:1 of either ground.
constexpr qreal kNearWhite = 0.70;
constexpr qreal kNearBlack = 0.03;
/// The share in per cent of what meets the ground that must be near its colour for a plate (a
/// cut-out logo's marks: text in the ground's colour already reads poorly) or a hairline.
constexpr int kPlateShare = 40;
constexpr int kHairlineShare = 50;

qreal luminance(QRgb pixel)
{
    const auto channel = [](int value) {
        const qreal c = value / 255.0;
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    return (0.2126 * channel(qRed(pixel))) + (0.7152 * channel(qGreen(pixel))) + (0.0722 * channel(qBlue(pixel)));
}

/// The ground of the other theme, a logo's plate when its marks are near this theme's ground.
QColor plateFor(bool dark)
{
    static QColor plates[2];
    QColor& plate = plates[dark ? 1 : 0];
    if (!plate.isValid()) {
        const tk::ui::Config& config = tk::ui::config();
        plate = tk::ui::tokensFor(config.brand, config.mood, !dark).panel;
    }
    return plate;
}

/// Reads the pictures of stations away from the window's thread. A picture not read yet is
/// asked for and the station's tile shows meanwhile; once read, it is kept in the pixmap cache
/// (which has a bound of its own) and the parts that asked paint again. A logo the station list
/// names by its address is fetched first, through the Logos set, a few at a time.
class LogoLoader : public QObject
{
public:
    static LogoLoader& instance()
    {
        static auto* loader = new LogoLoader(qApp);
        return *loader;
    }

    void setLogos(model::Logos* logos)
    {
        if (m_logos != nullptr) {
            m_logos->disconnect(this);
        }
        m_logos = logos;
        m_remote.clear();
        m_queue.clear();
        m_fetching = 0;
        m_open = 0;
        if (logos != nullptr) {
            connect(logos, &model::Logos::fetched, this,
                    [this](const QString& address, const QString& file) { answered(address, file); });
            connect(logos, &model::Logos::failed, this, [this](const QString& address) { answered(address, {}); });
        }
    }

    void ask(const QString& key, const QString& file, const QSize& pixels, QWidget* asker)
    {
        QList<QPointer<QWidget>>& askers = m_askers[key];
        if (asker != nullptr && !askers.contains(asker)) {
            askers.append(asker);
        }
        if (m_asked.contains(key)) {
            return;
        }
        m_asked.insert(key);
        QThreadPool::globalInstance()->start([this, key, file, pixels] {
            QImageReader reader(file);
            reader.setAutoTransform(true);
            QImage image = reader.read();
            LogoEdge edge;
            if (!image.isNull()) {
                // Kept with the logo when it was fetched; worked out here for any other file.
                edge = LogoEdge::fromText(image.text(kLogoEdgeKey)).value_or(logoEdgeOf(image));
                // A square-ish logo fills the tile; a wide or tall one shows whole across it.
                const qreal shape = static_cast<qreal>(image.width()) / std::max(1, image.height());
                const bool square = shape > 1 / kSquareEnough && shape < kSquareEnough;
                image = image.scaled(pixels, square ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio,
                                     Qt::SmoothTransformation);
            }
            QMetaObject::invokeMethod(
                this, [this, key, file, image, edge] { take(key, file, image, edge); }, Qt::QueuedConnection);
        });
    }

    /// The edge of the logo in `file`, once it has been read.
    [[nodiscard]] LogoEdge edgeOf(const QString& file) const { return m_edges.value(file); }

    /// The file the logo at `address` is kept in, once fetched; until then empty, and asked for
    /// on behalf of `asker`.
    QString remoteFile(const QString& address, QWidget* asker)
    {
        if (m_logos == nullptr) {
            return {};
        }
        auto it = m_remote.find(address);
        if (it != m_remote.end() && (it->state == Remote::Done || it->state == Remote::None)) {
            return it->file;
        }
        if (it == m_remote.end()) {
            it = m_remote.insert(address, Remote{});
        }
        if (asker != nullptr && !it->askers.contains(asker)) {
            it->askers.append(asker);
        }
        if (it->state == Remote::Waiting) {
            // The one asked for last goes first.
            m_queue.removeOne(address);
            m_queue.append(address);
        }
        if (!m_pumpSoon) {
            m_pumpSoon = true;
            QMetaObject::invokeMethod(this, [this] { pump(); }, Qt::QueuedConnection);
        }
        return {};
    }

private:
    struct Remote
    {
        enum State : std::uint8_t
        {
            Waiting,
            Fetching,
            Done,
            None,
        };
        State state = Waiting;
        /// A fetch that took too long and no longer holds a place among the few at once.
        bool slow = false;
        QElapsedTimer since;
        QString file;
        QList<QPointer<QWidget>> askers;
    };

    /// A fetch ends, answered or stopped: its place is free again.
    void ended(const Remote& remote)
    {
        --m_open;
        if (!remote.slow) {
            --m_fetching;
        }
    }

    explicit LogoLoader(QObject* parent)
        : QObject(parent)
    {
        m_sweep.setInterval(kSweepMs);
        connect(&m_sweep, &QTimer::timeout, this, &LogoLoader::sweep);
    }

    /// Whether a part on the screen still shows the station whose logo is at `address`.
    [[nodiscard]] bool wanted(const Remote& remote, const QString& address) const
    {
        return std::ranges::any_of(remote.askers, [&address](const QPointer<QWidget>& asker) {
            const QWidget* part = asker.data();
            return part != nullptr && part->isVisible() && part->property(kWantsLogo).toString() == address &&
                   !part->visibleRegion().isEmpty();
        });
    }

    void pump()
    {
        m_pumpSoon = false;
        model::Logos* logos = m_logos.data();
        while (logos != nullptr && m_fetching < kFetchesAtOnce && m_open < kMostOpen && !m_queue.isEmpty()) {
            const QString address = m_queue.takeLast();
            const auto it = m_remote.find(address);
            if (it == m_remote.end()) {
                continue;
            }
            if (!wanted(*it, address)) {
                // Asked again when a part paints it.
                m_remote.erase(it);
                continue;
            }
            it->state = Remote::Fetching;
            it->slow = false;
            it->since.start();
            ++m_fetching;
            ++m_open;
            logos->fetch(address);
        }
        if (m_open > 0 || !m_queue.isEmpty()) {
            if (!m_sweep.isActive()) {
                m_sweep.start();
            }
        } else {
            m_sweep.stop();
        }
    }

    /// Stops the fetches nothing on the screen wants any more, and lets the next ones start beside
    /// those that are slow to answer.
    void sweep()
    {
        model::Logos* logos = m_logos.data();
        if (logos == nullptr) {
            return;
        }
        for (auto it = m_remote.begin(); it != m_remote.end();) {
            if (it->state == Remote::Fetching && !wanted(*it, it.key())) {
                logos->cancel(it.key());
                ended(*it);
                it = m_remote.erase(it);
            } else {
                if (it->state == Remote::Fetching && !it->slow && it->since.elapsed() > kSlowMs) {
                    it->slow = true;
                    --m_fetching;
                }
                ++it;
            }
        }
        pump();
    }

    void answered(const QString& address, const QString& file)
    {
        const auto it = m_remote.find(address);
        if (it == m_remote.end()) {
            return;
        }
        if (it->state == Remote::Fetching) {
            ended(*it);
        }
        it->state = file.isEmpty() ? Remote::None : Remote::Done;
        it->file = file;
        for (const QPointer<QWidget>& asker : std::as_const(it->askers)) {
            if (QWidget* part = asker.data()) {
                part->update();
            }
        }
        it->askers.clear();
        pump();
    }

    void take(const QString& key, const QString& file, const QImage& image, const LogoEdge& edge)
    {
        const QList<QPointer<QWidget>> askers = m_askers.take(key);
        if (image.isNull()) {
            return;
        }
        m_edges.insert(file, edge);
        QPixmapCache::insert(key, QPixmap::fromImage(image));
        // Read again when the cache lets it go.
        m_asked.remove(key);
        for (const QPointer<QWidget>& asker : askers) {
            if (QWidget* part = asker.data()) {
                part->update();
            }
        }
    }

    QSet<QString> m_asked;
    QHash<QString, QList<QPointer<QWidget>>> m_askers;
    QHash<QString, LogoEdge> m_edges;
    QPointer<model::Logos> m_logos;
    QHash<QString, Remote> m_remote;
    QStringList m_queue;
    /// Fetches holding a place, and all those not answered yet.
    int m_fetching = 0;
    int m_open = 0;
    bool m_pumpSoon = false;
    QTimer m_sweep;
};

QPixmap logoPixmap(const QString& file, const QSizeF& size, qreal ratio, QWidget* asker, LogoEdge* edge)
{
    const QSize pixels = (size * ratio).toSize();
    const QString key = u"rb-logo:"_s + file + u':' + QString::number(pixels.width());
    QPixmap out;
    if (!QPixmapCache::find(key, &out)) {
        LogoLoader::instance().ask(key, file, pixels, asker);
        return {};
    }
    out.setDevicePixelRatio(ratio);
    *edge = LogoLoader::instance().edgeOf(file);
    return out;
}

/// The logo to paint for `station` and its edge, if it has one ready; asks for it otherwise.
QPixmap logoOf(QPainter* painter, const model::Station& station, const QSizeF& size, LogoEdge* edge)
{
    auto* asker = dynamic_cast<QWidget*>(painter->device());
    if (asker != nullptr && asker->property(kWantsLogo).toString() != station.logoAddress) {
        asker->setProperty(kWantsLogo, station.logoAddress);
    }
    const qreal ratio = painter->device()->devicePixelRatioF();
    if (!station.logoFile.isEmpty()) {
        return logoPixmap(station.logoFile, size, ratio, asker, edge);
    }
    if (station.logoAddress.isEmpty()) {
        return {};
    }
    const QString file = LogoLoader::instance().remoteFile(station.logoAddress, asker);
    return file.isEmpty() ? QPixmap() : logoPixmap(file, size, ratio, asker, edge);
}

} // namespace

void setLogos(model::Logos* logos)
{
    LogoLoader::instance().setLogos(logos);
}

QString LogoEdge::toText() const
{
    return u"%1 %2 %3"_s.arg(cutOut ? u"cut"_s : u"edge"_s).arg(light).arg(dark);
}

std::optional<LogoEdge> LogoEdge::fromText(const QString& text)
{
    const QStringList parts = text.split(u' ');
    bool lightOk = false;
    bool darkOk = false;
    if (parts.size() != 3 || (parts.at(0) != u"cut" && parts.at(0) != u"edge")) {
        return std::nullopt;
    }
    LogoEdge edge{.cutOut = parts.at(0) == u"cut", .light = parts.at(1).toInt(&lightOk), .dark = parts.at(2).toInt(&darkOk)};
    if (!lightOk || !darkOk || edge.light < 0 || edge.dark < 0 || edge.light + edge.dark > 100) {
        return std::nullopt;
    }
    return edge;
}

LogoEdge logoEdgeOf(const QImage& source)
{
    if (source.isNull()) {
        return {};
    }
    QImage image = source.convertToFormat(QImage::Format_ARGB32);
    if (std::max(image.width(), image.height()) > kEdgeSide) {
        image = image.scaled(kEdgeSide, kEdgeSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    const int w = image.width();
    const int h = image.height();
    const int ring = std::max(1, std::min(w, h) / kEdgeRing);
    const auto inRing = [w, h, ring](int x, int y) { return x < ring || y < ring || x >= w - ring || y >= h - ring; };
    int ringPixels = 0;
    int ringSeeThrough = 0;
    for (int y = 0; y < h; ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if (inRing(x, y)) {
                ++ringPixels;
                ringSeeThrough += qAlpha(line[x]) < kSeeThrough ? 1 : 0;
            }
        }
    }
    LogoEdge edge;
    edge.cutOut = ringSeeThrough * 2 > ringPixels;
    int meeting = 0;
    int light = 0;
    int dark = 0;
    for (int y = 0; y < h; ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < w; ++x) {
            if (qAlpha(line[x]) < kSeeThrough || (!edge.cutOut && !inRing(x, y))) {
                continue;
            }
            ++meeting;
            const qreal lum = luminance(line[x]);
            light += lum >= kNearWhite ? 1 : 0;
            dark += lum <= kNearBlack ? 1 : 0;
        }
    }
    if (meeting > 0) {
        edge.light = static_cast<int>(std::lround(100.0 * light / meeting));
        edge.dark = static_cast<int>(std::lround(100.0 * dark / meeting));
    }
    return edge;
}

LogoBacking logoBacking(const LogoEdge& edge, bool dark)
{
    const int near = dark ? edge.dark : edge.light;
    if (edge.cutOut) {
        return near >= kPlateShare ? LogoBacking::Plate : LogoBacking::Ground;
    }
    return near >= kHairlineShare ? LogoBacking::Hairline : LogoBacking::Ground;
}

QColor hueColor(int hue, qreal saturation, qreal lightness)
{
    return QColor::fromHslF(static_cast<float>(((hue % kHues) + kHues) % kHues) / kHues, static_cast<float>(saturation),
                            static_cast<float>(lightness));
}

QColor groundColor(int hue, qreal saturation, qreal lightness, qreal ratio)
{
    // A little over the ratio, so a colour rounded to 8 bits a channel still reaches it.
    constexpr qreal kMargin = 0.05;
    constexpr qreal kStep = 0.005;
    QColor ground = hueColor(hue, saturation, lightness);
    while (lightness > 0 && tk::ui::contrast(tk::ui::color(tk::ui::Tone::White), ground) < ratio + kMargin) {
        lightness = std::max(0.0, lightness - kStep);
        ground = hueColor(hue, saturation, lightness);
    }
    return ground;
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

namespace {

/// The first letter of `word` with the marks that belong to it (Hindi "बॉ", Tamil "சூ"), or
/// nothing when the word has no letter.
QString firstLetterOf(QStringView word)
{
    QTextBoundaryFinder letters(QTextBoundaryFinder::Grapheme, word.data(), static_cast<int>(word.size()));
    qsizetype from = 0;
    for (qsizetype to = letters.toNextBoundary(); to > 0; to = letters.toNextBoundary()) {
        if (word.at(from).isLetter()) {
            return word.mid(from, to - from).toString();
        }
        from = to;
    }
    return {};
}

/// Scripts with capitals, whose names read well as two initials; others (Hindi, Arabic,
/// Chinese, Thai and the rest) give the first letter of the name alone.
bool hasCapitals(QStringView letter)
{
    if (letter.isEmpty()) {
        return false;
    }
    const QChar::Script script = letter.front().script();
    return script == QChar::Script_Latin || script == QChar::Script_Cyrillic || script == QChar::Script_Greek
           || script == QChar::Script_Armenian;
}

} // namespace

QString initialsOf(const QString& name)
{
    static const QRegularExpression kQuietWords(u"^(fm|radio|del)$"_s, QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kSpaces(u"[\\s\\p{P}\\p{S}]+"_s, QRegularExpression::UseUnicodePropertiesOption);
    QStringList letters;
    QString number;
    // "D'Angelo" is one word.
    const QString joined = QString(name).remove(u'\'').remove(QChar(0x2019));
    for (const QString& word : joined.split(kSpaces, Qt::SkipEmptyParts)) {
        const QString letter = firstLetterOf(word);
        if (letter.isEmpty()) {
            // "93.5" or "88" is kept only for a name with no word in it.
            if (number.isEmpty() && word.front().isDigit()) {
                number = word.front();
            }
            continue;
        }
        if (kQuietWords.match(word).hasMatch()) {
            continue;
        }
        letters << letter.toUpper();
        if (letters.size() == 2 || !hasCapitals(letters.front())) {
            break;
        }
    }
    if (letters.size() == 2 && !hasCapitals(letters.at(1))) {
        letters.removeLast();
    }
    if (!letters.isEmpty()) {
        return letters.join(QString());
    }
    if (!number.isEmpty()) {
        return number;
    }
    // Only quiet words, as "Radio FM": its first letter.
    const QString first = firstLetterOf(name);
    return first.isEmpty() ? name.trimmed().left(1) : first.toUpper();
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
    LogoEdge edge;
    const QPixmap logo = look.song ? QPixmap() : logoOf(painter, station, box.size(), &edge);
    if (!logo.isNull()) {
        const bool dark = tk::ui::isDark();
        const LogoBacking backing = logoBacking(edge, dark);
        painter->fillPath(shape, backing == LogoBacking::Plate ? plateFor(dark) : tk::ui::tokens().panel);
        const QSizeF shown = logo.deviceIndependentSize();
        painter->drawPixmap(QPointF(box.center().x() - (shown.width() / 2), box.center().y() - (shown.height() / 2)), logo);
        if (backing == LogoBacking::Hairline) {
            // Inside the tile, so the clip keeps it whole.
            QPen line(tk::ui::tokens().border, 1);
            line.setCosmetic(true);
            painter->setPen(line);
            painter->setBrush(Qt::NoBrush);
            const qreal round = std::max(0.0, corner - 0.5);
            painter->drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), round, round);
        }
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
        tile.setColorAt(0, groundColor(hue, kTileFrom[0], kTileFrom[1], kInitialsOnGround));
        tile.setColorAt(1, groundColor(hue + kTileShift, kTileTo[0], kTileTo[1], kInitialsOnGround));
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

void StationArt::setCover(const QString& file)
{
    if (file != m_cover) {
        m_cover = file;
        update();
    }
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
    const QRectF box((width() - side) / 2, (height() - side) / 2, side, side);
    const qreal corner = tk::ui::scaled(8);
    if (m_song && !m_cover.isEmpty()) {
        const qreal dpr = devicePixelRatioF();
        const QSize want = (box.size() * dpr).toSize();
        if (m_scaledFrom != m_cover || m_scaledFor != want) {
            // Read at the size drawn (a 500 px cover in a 48 px tile), once for every tile of
            // that size: a list's rows show the same covers again as they scroll.
            const QString key = u"cover:%1:%2x%3"_s.arg(m_cover).arg(want.width()).arg(want.height());
            if (!QPixmapCache::find(key, &m_scaled)) {
                QImageReader reader(m_cover);
                const QSize full = reader.size();
                if (full.isValid()) {
                    reader.setScaledSize(full.scaled(want, Qt::KeepAspectRatioByExpanding));
                }
                m_scaled = QPixmap::fromImage(reader.read());
                if (!m_scaled.isNull()) {
                    QPixmapCache::insert(key, m_scaled);
                }
            }
            m_scaledFrom = m_cover;
            m_scaledFor = want;
            m_scaled.setDevicePixelRatio(dpr);
        }
        if (!m_scaled.isNull()) {
            p.setRenderHint(QPainter::Antialiasing);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            QPainterPath shape;
            shape.addRoundedRect(box, corner, corner);
            p.setClipPath(shape);
            // Cut to a square from the middle.
            const QSizeF shown = m_scaled.deviceIndependentSize();
            p.drawPixmap(QPointF(box.center().x() - (shown.width() / 2), box.center().y() - (shown.height() / 2)),
                         m_scaled);
            return;
        }
    }
    paintStationArt(&p, box, m_station, corner, ArtLook{.letters = 0, .song = m_song});
}

} // namespace radiobox::ui
