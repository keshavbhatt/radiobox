#include "ui/parts/station_art.h"

#include "tk/ui/icons.h"
#include "tk/ui/style.h"
#include "tk/ui/tokens.h"
#include "ui/model/sources.h"
#include "ui/parts/art_fade.h"
#include "ui/parts/text_lines.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QHash>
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
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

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
            std::optional<LogoColours> framed;
            if (!image.isNull()) {
                // Kept with the logo when it was fetched; worked out here for any other file.
                edge = LogoEdge::fromText(image.text(kLogoEdgeKey)).value_or(logoEdgeOf(image));
                if (const int side = framedLogoSide(image.size(), pixels.width()); side > 0) {
                    // Too small to fill the tile without a blur: drawn sharp on a light in its colours.
                    framed = logoColoursOf(image);
                    image = image.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                } else {
                    // A square-ish logo fills the tile; a wide or tall one shows whole across it.
                    const qreal shape = static_cast<qreal>(image.width()) / std::max(1, image.height());
                    const bool square = shape > 1 / kSquareEnough && shape < kSquareEnough;
                    image = image.scaled(pixels, square ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio,
                                         Qt::SmoothTransformation);
                }
            }
            QMetaObject::invokeMethod(
                this, [this, key, file, image, edge, framed] { take(key, file, image, edge, framed); },
                Qt::QueuedConnection);
        });
    }

    /// The edge of the logo in `file`, once it has been read.
    [[nodiscard]] LogoEdge edgeOf(const QString& file) const { return m_edges.value(file); }
    /// The colours of the logo kept under `key`, when it is too small to fill its tile.
    [[nodiscard]] std::optional<LogoColours> framedOf(const QString& key) const { return m_framed.value(key); }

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
        if (!file.isEmpty()) {
            Q_EMIT logoArrivals()->arrived();
        }
        for (const QPointer<QWidget>& asker : std::as_const(it->askers)) {
            if (QWidget* part = asker.data()) {
                part->update();
            }
        }
        it->askers.clear();
        pump();
    }

    void take(const QString& key, const QString& file, const QImage& image, const LogoEdge& edge,
              const std::optional<LogoColours>& framed)
    {
        const QList<QPointer<QWidget>> askers = m_askers.take(key);
        if (image.isNull()) {
            return;
        }
        m_edges.insert(file, edge);
        m_framed.insert(key, framed);
        QPixmapCache::insert(key, QPixmap::fromImage(image));
        // Read again when the cache lets it go.
        m_asked.remove(key);
        Q_EMIT logoArrivals()->arrived();
        for (const QPointer<QWidget>& asker : askers) {
            if (QWidget* part = asker.data()) {
                part->update();
            }
        }
    }

    QSet<QString> m_asked;
    QHash<QString, QList<QPointer<QWidget>>> m_askers;
    QHash<QString, LogoEdge> m_edges;
    QHash<QString, std::optional<LogoColours>> m_framed;
    QPointer<model::Logos> m_logos;
    QHash<QString, Remote> m_remote;
    QStringList m_queue;
    /// Fetches holding a place, and all those not answered yet.
    int m_fetching = 0;
    int m_open = 0;
    bool m_pumpSoon = false;
    QTimer m_sweep;
};

QPixmap logoPixmap(const QString& file, const QSizeF& size, qreal ratio, QWidget* asker, LogoEdge* edge,
                   std::optional<LogoColours>* framed)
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
    *framed = LogoLoader::instance().framedOf(key);
    return out;
}

/// The logo to paint for `station` and its edge, if it has one ready; asks for it otherwise.
QPixmap logoOf(QPainter* painter, const model::Station& station, const QSizeF& size, LogoEdge* edge,
               std::optional<LogoColours>* framed)
{
    auto* asker = dynamic_cast<QWidget*>(painter->device());
    if (asker != nullptr && asker->property(kWantsLogo).toString() != station.logoAddress) {
        asker->setProperty(kWantsLogo, station.logoAddress);
    }
    const qreal ratio = painter->device()->devicePixelRatioF();
    if (!station.logoFile.isEmpty()) {
        return logoPixmap(station.logoFile, size, ratio, asker, edge, framed);
    }
    if (station.logoAddress.isEmpty()) {
        return {};
    }
    const QString file = LogoLoader::instance().remoteFile(station.logoAddress, asker);
    return file.isEmpty() ? QPixmap() : logoPixmap(file, size, ratio, asker, edge, framed);
}

} // namespace

LogoArrivals* logoArrivals()
{
    static auto* arrivals = new LogoArrivals(qApp);
    return arrivals;
}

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
    const int alike = dark ? edge.dark : edge.light;
    if (edge.cutOut) {
        return alike >= kPlateShare ? LogoBacking::Plate : LogoBacking::Ground;
    }
    return alike >= kHairlineShare ? LogoBacking::Hairline : LogoBacking::Ground;
}

LogoColours logoColoursOf(const QImage& source)
{
    constexpr int kSide = 32;
    constexpr int kBins = 36;
    constexpr int kBinWidth = kHues / kBins;
    // A pixel counts by how colourful it is; under this much it is grey.
    constexpr qreal kColourful = 0.15;
    // Colourful pixels must weigh this share of the logo for its hues to be taken.
    constexpr qreal kEnough = 0.08;
    // The second hue: this far round the wheel from the first, and weighing this share of it.
    constexpr int kApart = 4;
    constexpr qreal kSecondShare = 0.25;
    constexpr int kNear = 30;
    if (source.isNull()) {
        return {};
    }
    QImage image = source.convertToFormat(QImage::Format_ARGB32);
    if (std::max(image.width(), image.height()) > kSide) {
        image = image.scaled(kSide, kSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    std::array<qreal, kBins> bins{};
    std::array<qreal, kBins> sines{};
    std::array<qreal, kBins> cosines{};
    qreal colourful = 0;
    int seen = 0;
    for (int y = 0; y < image.height(); ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            if (qAlpha(line[x]) < kSeeThrough) {
                continue;
            }
            ++seen;
            const QColor c(line[x]);
            const int high = std::max({c.red(), c.green(), c.blue()});
            const int low = std::min({c.red(), c.green(), c.blue()});
            const qreal chroma = (high - low) / 255.0;
            if (chroma < kColourful || c.hue() < 0) {
                continue;
            }
            const auto bin = static_cast<std::size_t>(std::min(kBins - 1, c.hue() / kBinWidth));
            const qreal rad = c.hue() * std::numbers::pi / 180.0;
            bins.at(bin) += chroma;
            sines.at(bin) += chroma * std::sin(rad);
            cosines.at(bin) += chroma * std::cos(rad);
            colourful += chroma;
        }
    }
    if (seen == 0 || colourful < kEnough * seen) {
        return {};
    }
    // The hue of a bin and its two neighbours, averaged round the wheel.
    const auto hueAround = [&](int bin) {
        qreal sx = 0;
        qreal cx = 0;
        for (int d = -1; d <= 1; ++d) {
            const auto at = static_cast<std::size_t>((bin + d + kBins) % kBins);
            sx += sines.at(at);
            cx += cosines.at(at);
        }
        const int hue = static_cast<int>(std::lround(std::atan2(sx, cx) * 180.0 / std::numbers::pi));
        return (hue + kHues) % kHues;
    };
    const auto first = static_cast<int>(std::distance(bins.begin(), std::ranges::max_element(bins)));
    int second = -1;
    for (int bin = 0; bin < kBins; ++bin) {
        const int apart = std::min((bin - first + kBins) % kBins, (first - bin + kBins) % kBins);
        if (apart >= kApart && bins.at(static_cast<std::size_t>(bin)) >= kSecondShare * bins.at(static_cast<std::size_t>(first))
            && (second < 0 || bins.at(static_cast<std::size_t>(bin)) > bins.at(static_cast<std::size_t>(second)))) {
            second = bin;
        }
    }
    LogoColours colours{.colourful = true, .hue = hueAround(first), .second = 0};
    colours.second = second >= 0 ? hueAround(second) : (colours.hue + kNear) % kHues;
    return colours;
}

int framedLogoSide(const QSize& logo, int tile)
{
    const int longer = std::max(logo.width(), logo.height());
    if (longer <= 0 || tile <= 0 || longer >= tile * kLogoFillShare) {
        return 0;
    }
    return std::max(1, std::min(2 * longer, tile / 2));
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

namespace {

/// A rounded box's soft shadow: the box `size` with corners `round`, blurred to fade out over
/// `spread` on every side, in `colour` (its alpha the strength under the box), for a screen of
/// `ratio`. Three box blurs, close to a Gaussian; made once for each size and kept.
const QImage& softShadow(const QSizeF& size, qreal round, qreal spread, const QColor& colour, qreal ratio)
{
    thread_local QHash<QString, QImage> made;
    const QString key = QString::number(size.width()) + u'x' + QString::number(size.height()) + u'r' +
                        QString::number(round) + u's' + QString::number(spread) + u'c' +
                        colour.name(QColor::HexArgb) + u'@' + QString::number(ratio);
    if (const auto it = made.constFind(key); it != made.constEnd()) {
        return it.value();
    }
    constexpr int kPasses = 3;
    constexpr int kKept = 24;
    const int reach = std::max(1, static_cast<int>(std::lround(spread * ratio)));
    const int radius = std::max(1, reach / kPasses);
    const QSize box(static_cast<int>(std::lround(size.width() * ratio)), static_cast<int>(std::lround(size.height() * ratio)));
    QImage alpha(box + QSize(2 * reach, 2 * reach), QImage::Format_Alpha8);
    alpha.fill(0);
    {
        QPainter p(&alpha);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        // The shape, as a mask: only its alpha counts.
        QColor solid = colour;
        solid.setAlpha(255);
        p.setBrush(solid);
        p.drawRoundedRect(QRectF(QPointF(reach, reach), QSizeF(box)), round * ratio, round * ratio);
    }
    const int w = alpha.width();
    const int h = alpha.height();
    std::vector<int> line(static_cast<std::size_t>(std::max(w, h)));
    // One pass along a row or a column of `count` values, `step` bytes apart from `first`.
    const auto blurLine = [&line, radius](uchar* first, int count, qsizetype step) {
        for (int i = 0; i < count; ++i) {
            line[static_cast<std::size_t>(i)] = first[i * step];
        }
        const auto at = [&line, count](int i) { return i < 0 || i >= count ? 0 : line[static_cast<std::size_t>(i)]; };
        const int width = (2 * radius) + 1;
        int sum = 0;
        for (int i = -radius; i <= radius; ++i) {
            sum += at(i);
        }
        for (int i = 0; i < count; ++i) {
            first[i * step] = static_cast<uchar>(sum / width);
            sum += at(i + radius + 1) - at(i - radius);
        }
    };
    for (int pass = 0; pass < kPasses; ++pass) {
        for (int y = 0; y < h; ++y) {
            blurLine(alpha.scanLine(y), w, 1);
        }
        for (int x = 0; x < w; ++x) {
            blurLine(alpha.scanLine(0) + x, h, alpha.bytesPerLine());
        }
    }
    QImage out(alpha.size(), QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < h; ++y) {
        const uchar* from = alpha.constScanLine(y);
        auto* to = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const int a = from[x] * colour.alpha() / 255;
            to[x] = qRgba(colour.red() * a / 255, colour.green() * a / 255, colour.blue() * a / 255, a);
        }
    }
    out.setDevicePixelRatio(ratio);
    if (made.size() >= kKept) {
        made.clear();
    }
    return made.insert(key, out).value();
}

/// A logo too small for its tile: sharp in the middle, on a soft light in its own two colours
/// (or the station's, for a grey one) mixed into the window's ground, so it suits either theme.
void paintFramedLogo(QPainter* painter, const QRectF& box, const QPainterPath& shape, const QPixmap& logo,
                     const LogoEdge& edge, const LogoColours& colours)
{
    // As the mock draws it: a ground of the first hue, a light of it at the top left and one of
    // the second at the bottom right.
    constexpr qreal kGround[] = {0.45, 0.30};
    constexpr qreal kGroundShare = 0.7;
    constexpr qreal kFirst[] = {0.75, 0.55, 0.70};
    constexpr qreal kSecond[] = {0.70, 0.45, 0.60};
    constexpr QPointF kFirstAt{0.18, 0.12};
    constexpr QPointF kSecondAt{0.92, 0.96};
    constexpr qreal kReach = 0.85;
    // The logo's plate: rounded by this share of its side, a cut-out one padded by this share, and
    // a soft shadow under it in rings this share of its side apart.
    constexpr qreal kRound = 0.14;
    constexpr qreal kPad = 0.12;
    // Its shadow: spread over this share of its side, dropped by this share, this strong under it
    // and fading to nothing at the spread's end (owner, 2026-12-21: the rings were too dark and
    // too tight).
    constexpr qreal kShadowSpread = 0.11;
    constexpr qreal kShadowDrop = 0.035;
    constexpr int kShadowPeak = 72;
    const bool dark = tk::ui::isDark();
    const QColor bg = tk::ui::tokens().bg;
    const QColor ground = hueColor(colours.hue, kGround[0], kGround[1]);
    const auto mix = [](const QColor& a, const QColor& b, qreal share) {
        const auto channel = [share](int x, int y) { return static_cast<int>(std::lround((x * share) + (y * (1 - share)))); };
        return QColor(channel(a.red(), b.red()), channel(a.green(), b.green()), channel(a.blue(), b.blue()));
    };
    painter->fillPath(shape, mix(ground, bg, kGroundShare));
    const auto light = [&](const QPointF& at, int hue, const qreal (&hsl)[3]) {
        QRadialGradient glow(box.left() + (box.width() * at.x()), box.top() + (box.height() * at.y()), box.width() * kReach);
        QColor c = hueColor(hue, hsl[0], hsl[1]);
        c.setAlphaF(static_cast<float>(hsl[2]));
        glow.setColorAt(0, c);
        c.setAlphaF(0);
        glow.setColorAt(1, c);
        painter->fillPath(shape, glow);
    };
    light(kFirstAt, colours.hue, kFirst);
    light(kSecondAt, colours.second, kSecond);

    const QSizeF shown = logo.deviceIndependentSize();
    const QRectF logoBox(box.center().x() - (shown.width() / 2), box.center().y() - (shown.height() / 2), shown.width(),
                         shown.height());
    const qreal longer = std::max(shown.width(), shown.height());
    const qreal pad = edge.cutOut ? longer * kPad : 0;
    const QRectF plate = logoBox.adjusted(-pad, -pad, pad, pad);
    const qreal round = std::max(plate.width(), plate.height()) * kRound;
    painter->save();
    painter->setPen(Qt::NoPen);
    // A soft shadow, blurred from the plate's own shape: lighter than the ground under the logo,
    // fading out evenly round it.
    const qreal ratio = painter->device() != nullptr ? painter->device()->devicePixelRatioF() : 1.0;
    QColor shade = onPicture::shadow();
    shade.setAlpha(kShadowPeak);
    const qreal spread = longer * kShadowSpread;
    const QImage shadow = softShadow(plate.size(), round, spread, shade, ratio);
    painter->drawImage(plate.topLeft() - QPointF(spread, spread) + QPointF(0, longer * kShadowDrop), shadow);
    QPainterPath plateShape;
    plateShape.addRoundedRect(plate, round, round);
    if (edge.cutOut) {
        painter->fillPath(plateShape, logoBacking(edge, dark) == LogoBacking::Plate ? plateFor(dark) : tk::ui::tokens().panel);
    }
    painter->setClipPath(plateShape, Qt::IntersectClip);
    painter->drawPixmap(logoBox.topLeft(), logo);
    painter->restore();
}

} // namespace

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
    std::optional<LogoColours> framed;
    const QPixmap logo = look.song ? QPixmap() : logoOf(painter, station, box.size(), &edge, &framed);
    if (!logo.isNull() && framed.has_value()) {
        paintFramedLogo(painter, box, shape, logo, edge, framed->colourful ? *framed : LogoColours{.colourful = false, .hue = hue, .second = hue + kTileShift});
    } else if (!logo.isNull()) {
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

void StationArt::setPlaying(const model::Station& station, const QString& cover)
{
    // The player's state comes many times a second: only another picture fades in.
    const QString playing = station.id + u'\n' + station.logoFile + u'\n' + station.logoAddress + u'\n' + cover;
    if (playing != m_playing) {
        if (m_fade == nullptr) {
            m_fade = new ArtFade(this);
        }
        if (!m_playing.isEmpty()) {
            m_fade->from();
        }
        m_playing = playing;
    }
    m_station = station;
    m_song = false;
    m_cover = cover;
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
    const qreal fadingIn = m_fade != nullptr ? m_fade->paintBefore(&p) : 1.0;
    p.setOpacity((m_faded ? kFaded : 1.0) * fadingIn);
    const qreal side = std::min(width(), height());
    const QRectF box((width() - side) / 2, (height() - side) / 2, side, side);
    const qreal corner = tk::ui::scaled(8);
    if (!m_cover.isEmpty()) {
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
