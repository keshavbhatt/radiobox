#include "ui/player/cover_accent.h"

#include "tk/ui/style.h"
#include "ui/parts/station_art.h"

#include <QEasingCurve>
#include <QImageReader>
#include <QPainter>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <numbers>

namespace radiobox::ui::player {

namespace {

/// The side a picture is read at to find its hue: enough pixels for thin lettering to keep its
/// colour (a red title on a brown cover).
constexpr int kSample = 64;
/// A picture of dull colours with a vivid part (lettering, a stripe): the vivid part's hue when
/// at least this share of the pixels is vivid. 0.75% of a cover is a title in a few lines.
constexpr qreal kVividShare = 0.0075;
constexpr float kVividSaturation = 0.45F;
constexpr float kVividValue = 0.35F;
constexpr int kHueBins = 36;
/// A muted picture has a tint of its own when its pixels are this colourful on average
/// (saturation times value: a sage green cover 0.09, a black and white one 0.00 to 0.01) ...
constexpr qreal kTintEnough = 0.05;
/// ... and its colours lean this much one way round the wheel (1: all one hue).
constexpr qreal kTintOneHue = 0.6;
/// The player's brand from a hue: a colour strong enough to fill the main parts in the light
/// theme, and a lighter one for the dark, as the eight accent colours have.
constexpr float kSaturation = 0.70F;
constexpr float kLightness = 0.46F;
constexpr float kSaturationOnDark = 0.85F;
constexpr float kLightnessOnDark = 0.68F;
constexpr int kTurn = 360;

/// Degrees between two hues, round the wheel.
int hueDistance(int a, int b)
{
    const int apart = std::abs(a - b) % kTurn;
    return std::min(apart, kTurn - apart);
}

/// The app's own brand, to fade from or to: its dark form as the kit would work it out when it
/// has none.
std::pair<QColor, QColor> appBrand()
{
    const tk::ui::Brand& brand = tk::ui::config().brand;
    return {brand.brand, brand.brandOnDark.value_or(brand.brand)};
}

} // namespace

CoverAccent::CoverAccent(QObject* parent)
    : QObject(parent)
{
    connect(logoArrivals(), &LogoArrivals::arrived, this, [this] {
        // Many logos come at once while a list fills: read again once, after them.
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

CoverAccent::~CoverAccent()
{
    for (Scope* scope : std::as_const(m_scopes)) {
        if (scope->widget != nullptr) {
            tk::ui::setScopedBrand(scope->widget, {});
        }
        delete scope;
    }
}

std::optional<int> CoverAccent::hueOf(const QImage& picture)
{
    const LogoColours colours = logoColoursOf(picture);
    if (colours.colourful) {
        return colours.hue;
    }
    // Mostly black, white, grey or brown, with a vivid part: that part's colour, as a designer
    // would take the red title off a dark cover (owner, 2026-12-21).
    const QImage straight = picture.convertToFormat(QImage::Format_ARGB32);
    std::array<qreal, kHueBins> bins{};
    int counted = 0;
    int vivid = 0;
    // The whole picture's tint, as the backdrop reads it: hues round the wheel, each pixel weighed
    // by how colourful it is.
    qreal tintX = 0;
    qreal tintY = 0;
    qreal tintWeight = 0;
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
            tintX += weight * std::cos(angle);
            tintY += weight * std::sin(angle);
            tintWeight += weight;
            if (saturation < kVividSaturation || value < kVividValue) {
                continue;
            }
            ++vivid;
            const auto bin = std::min(static_cast<std::size_t>(hue * kHueBins), bins.size() - 1);
            bins.at(bin) += static_cast<qreal>(saturation * value);
        }
    }
    if (counted == 0) {
        return std::nullopt;
    }
    if (vivid < std::max(1.0, kVividShare * counted)) {
        // Muted all over, in one hue (a sage green, a sepia): that hue, as the backdrop takes it,
        // so the window and its accent come from one picture (owner, 2026-12-21: blue bars, from
        // the station's logo, under a green cover and a green backdrop). A picture with next to
        // no colour, or with colours that cancel out, has none.
        const qreal length = std::hypot(tintX, tintY);
        if (tintWeight / counted < kTintEnough || length < kTintOneHue * tintWeight) {
            return std::nullopt;
        }
        const qreal turns = std::atan2(tintY, tintX) / (2 * std::numbers::pi);
        return static_cast<int>(std::lround((turns < 0 ? turns + 1 : turns) * kTurn)) % kTurn;
    }
    const auto top = static_cast<int>(std::distance(bins.begin(), std::ranges::max_element(bins)));
    return (top * kTurn / kHueBins) + (kTurn / kHueBins / 2);
}

tk::ui::Brand CoverAccent::brandOf(int hue)
{
    const float h = static_cast<float>(((hue % kTurn) + kTurn) % kTurn) / static_cast<float>(kTurn);
    tk::ui::Brand brand;
    brand.brand = QColor::fromHslF(h, kSaturation, kLightness);
    brand.brandOnDark = QColor::fromHslF(h, kSaturationOnDark, kLightnessOnDark);
    brand.redBrand = false;
    return brand;
}

void CoverAccent::setEnabled(bool enabled)
{
    if (enabled == m_enabled) {
        return;
    }
    m_enabled = enabled;
    follow();
}

void CoverAccent::setArt(const model::Station& station, const model::Song& song, bool songPicture)
{
    // The player's state changes many times a second: a picture is read again only for another.
    const QString cover = songPicture ? song.coverFile : QString();
    const QString key = station.id + u'\n' + station.logoFile + u'\n' + cover;
    if (key == m_artFor) {
        return;
    }
    m_artFor = key;
    m_station = station;
    m_song = song;
    m_songPicture = songPicture;
    m_fromStation = false;
    std::optional<int> hue;
    if (station.isValid()) {
        const auto sampleOf = [](const auto& draw) {
            QImage sample(kSample, kSample, QImage::Format_ARGB32_Premultiplied);
            sample.fill(Qt::transparent);
            QPainter p(&sample);
            draw(p, sample.rect());
            return sample;
        };
        if (!cover.isEmpty()) {
            QImageReader reader(cover);
            reader.setScaledSize(QSize(kSample, kSample));
            const QImage picture = reader.read();
            if (!picture.isNull()) {
                hue = hueOf(sampleOf([&picture](QPainter& p, const QRect& box) { p.drawImage(box, picture); }));
            }
        }
        // No cover, or one in black and white: the station picture's colour.
        if (!hue) {
            m_fromStation = true;
            hue = hueOf(sampleOf([&station](QPainter& p, const QRect& box) {
                paintStationArt(&p, QRectF(box), station, 0, ArtLook{.letters = 0, .song = false});
            }));
        }
    }
    // An album's covers in nearly one colour keep it.
    if (hue && m_hue && hueDistance(*hue, *m_hue) <= kSameHue) {
        return;
    }
    if (hue == m_hue) {
        return;
    }
    m_hue = hue;
    follow();
}

void CoverAccent::addScope(QWidget* scope, bool active)
{
    if (scope == nullptr) {
        return;
    }
    for (Scope* known : std::as_const(m_scopes)) {
        if (known->widget == scope) {
            setActive(scope, active);
            return;
        }
    }
    auto* entry = new Scope;
    entry->widget = scope;
    entry->active = active;
    entry->fade = new QVariantAnimation(this);
    entry->fade->setStartValue(0.0);
    entry->fade->setEndValue(1.0);
    entry->fade->setEasingCurve(QEasingCurve::InOutQuad);
    connect(entry->fade, &QVariantAnimation::valueChanged, this,
            [entry](const QVariant& value) { step(*entry, value.toReal()); });
    connect(entry->fade, &QVariantAnimation::finished, this, [entry] { settle(*entry); });
    connect(scope, &QObject::destroyed, this, [this, entry] {
        entry->fade->stop();
        m_scopes.removeOne(entry);
        delete entry;
    });
    m_scopes.append(entry);
    follow(*entry);
}

void CoverAccent::step(Scope& scope, qreal t)
{
    if (scope.widget == nullptr) {
        return;
    }
    const auto [to, toDark] = scope.target ? std::pair{brandOf(*scope.target).brand, *brandOf(*scope.target).brandOnDark}
                                           : appBrand();
    scope.shown = tk::ui::mix(scope.from, to, t);
    scope.shownDark = tk::ui::mix(scope.fromDark, toDark, t);
    tk::ui::Brand brand;
    brand.brand = scope.shown;
    brand.brandOnDark = scope.shownDark;
    brand.redBrand = false;
    tk::ui::setScopedBrand(scope.widget, brand);
}

void CoverAccent::settle(Scope& scope)
{
    // Back to the app's colour: the scope draws with the app's own tokens again, so a later
    // change of accent in Settings reaches it too.
    if (!scope.target) {
        scope.shown = {};
        scope.shownDark = {};
        if (scope.widget != nullptr) {
            tk::ui::setScopedBrand(scope.widget, {});
        }
    }
}

void CoverAccent::setActive(QWidget* scope, bool active)
{
    for (Scope* known : std::as_const(m_scopes)) {
        if (known->widget == scope && known->active != active) {
            known->active = active;
            follow(*known);
        }
    }
}

std::optional<int> CoverAccent::wanted(const Scope& scope) const
{
    return m_enabled && scope.active ? m_hue : std::nullopt;
}

void CoverAccent::follow()
{
    for (Scope* scope : std::as_const(m_scopes)) {
        follow(*scope);
    }
}

void CoverAccent::follow(Scope& scope)
{
    const std::optional<int> target = wanted(scope);
    if (scope.sent && target == scope.target) {
        return;
    }
    const bool first = !scope.sent;
    scope.sent = true;
    scope.target = target;
    scope.fade->stop();
    // From the colour shown now: the app's when the scope has none of its own.
    const auto [app, appDark] = appBrand();
    scope.from = scope.shown.isValid() ? scope.shown : app;
    scope.fromDark = scope.shownDark.isValid() ? scope.shownDark : appDark;
    if (first && !target) {
        return;
    }
    // At once where nobody would see a fade: animations off, or the part not on screen.
    const int ms = tk::ui::duration(kFadeMs);
    const QWidget* widget = scope.widget.data();
    if (ms <= 0 || widget == nullptr || !widget->isVisible()) {
        step(scope, 1.0);
        settle(scope);
        return;
    }
    scope.fade->setDuration(ms);
    scope.fade->start();
}

} // namespace radiobox::ui::player
