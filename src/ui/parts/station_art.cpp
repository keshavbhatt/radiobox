#include "ui/parts/station_art.h"

#include "tk/ui/icons.h"
#include "tk/ui/style.h"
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
            if (!image.isNull()) {
                // A square-ish logo fills the tile; a wide or tall one shows whole across it.
                const qreal shape = static_cast<qreal>(image.width()) / std::max(1, image.height());
                const bool square = shape > 1 / kSquareEnough && shape < kSquareEnough;
                image = image.scaled(pixels, square ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio,
                                     Qt::SmoothTransformation);
            }
            QMetaObject::invokeMethod(this, [this, key, image] { take(key, image); }, Qt::QueuedConnection);
        });
    }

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

    void take(const QString& key, const QImage& image)
    {
        const QList<QPointer<QWidget>> askers = m_askers.take(key);
        if (image.isNull()) {
            return;
        }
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
    QPointer<model::Logos> m_logos;
    QHash<QString, Remote> m_remote;
    QStringList m_queue;
    /// Fetches holding a place, and all those not answered yet.
    int m_fetching = 0;
    int m_open = 0;
    bool m_pumpSoon = false;
    QTimer m_sweep;
};

QPixmap logoPixmap(const QString& file, const QSizeF& size, qreal ratio, QWidget* asker)
{
    const QSize pixels = (size * ratio).toSize();
    const QString key = u"rb-logo:"_s + file + u':' + QString::number(pixels.width());
    QPixmap out;
    if (!QPixmapCache::find(key, &out)) {
        LogoLoader::instance().ask(key, file, pixels, asker);
        return {};
    }
    out.setDevicePixelRatio(ratio);
    return out;
}

/// The logo to paint for `station`, if it has one ready; asks for it otherwise.
QPixmap logoOf(QPainter* painter, const model::Station& station, const QSizeF& size)
{
    auto* asker = dynamic_cast<QWidget*>(painter->device());
    if (asker != nullptr && asker->property(kWantsLogo).toString() != station.logoAddress) {
        asker->setProperty(kWantsLogo, station.logoAddress);
    }
    const qreal ratio = painter->device()->devicePixelRatioF();
    if (!station.logoFile.isEmpty()) {
        return logoPixmap(station.logoFile, size, ratio, asker);
    }
    if (station.logoAddress.isEmpty()) {
        return {};
    }
    const QString file = LogoLoader::instance().remoteFile(station.logoAddress, asker);
    return file.isEmpty() ? QPixmap() : logoPixmap(file, size, ratio, asker);
}

} // namespace

void setLogos(model::Logos* logos)
{
    LogoLoader::instance().setLogos(logos);
}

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
    const QPixmap logo = look.song ? QPixmap() : logoOf(painter, station, box.size());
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
