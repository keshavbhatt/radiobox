#include "ui/parts/picture_hue.h"

#include <QColor>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numeric>

namespace radiobox::ui {

namespace {

constexpr int kSteps = 36;
constexpr int kTurn = 360;
/// A picture gives no hue under this mean weight (the cube of saturation times value) at 64 px:
/// black and white covers 0, two vivid pixels in 4096 0.0002, one blue word on a black and white
/// cover 0.001, a sage green cover 0.0012.
constexpr qreal kLeast = 0.0003;
/// A second hue stands this many steps from the first at least, with this share of its weight.
constexpr int kSecondApart = 4;
constexpr qreal kSecondShare = 0.15;

using Steps = std::array<qreal, kSteps>;

struct Weighed
{
    Steps steps{};
    int counted = 0;
    qreal chroma = 0;
};

Weighed weigh(const QImage& picture)
{
    QImage straight = picture.convertToFormat(QImage::Format_ARGB32);
    if (std::max(straight.width(), straight.height()) > kPictureHueSide) {
        straight = straight.scaled(kPictureHueSide, kPictureHueSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    Weighed out;
    for (int y = 0; y < straight.height(); ++y) {
        for (int x = 0; x < straight.width(); ++x) {
            const QColor c = straight.pixelColor(x, y);
            if (c.alpha() < 128) {
                continue;
            }
            ++out.counted;
            float hue = 0;
            float saturation = 0;
            float value = 0;
            c.getHsvF(&hue, &saturation, &value);
            if (hue < 0) {
                continue;
            }
            const qreal colourful = static_cast<qreal>(saturation) * static_cast<qreal>(value);
            out.chroma += colourful;
            const auto step = std::min(static_cast<std::size_t>(hue * kSteps), out.steps.size() - 1);
            out.steps.at(step) += colourful * colourful * colourful;
        }
    }
    return out;
}

/// Each step with half of each neighbour's weight: a hue on the line between two steps counts
/// whole.
Steps smoothed(const Steps& steps)
{
    Steps out{};
    const auto at = [&steps](int j) { return steps.at(static_cast<std::size_t>((j + kSteps) % kSteps)); };
    for (int i = 0; i < kSteps; ++i) {
        out.at(static_cast<std::size_t>(i)) = at(i) + (0.5 * (at(i - 1) + at(i + 1)));
    }
    return out;
}

/// The heaviest step, leaving out those within `apart` steps of `away` (none left out for -1).
int heaviest(const Steps& steps, int away = -1, int apart = 0)
{
    int best = -1;
    for (int i = 0; i < kSteps; ++i) {
        if (away >= 0 && std::min(std::abs(i - away), kSteps - std::abs(i - away)) < apart) {
            continue;
        }
        if (best < 0 || steps.at(static_cast<std::size_t>(i)) > steps.at(static_cast<std::size_t>(best))) {
            best = i;
        }
    }
    return best;
}

int hueAt(int step)
{
    return (step * kTurn / kSteps) + (kTurn / kSteps / 2);
}

} // namespace

PictureHues pictureHues(const QImage& picture)
{
    PictureHues out;
    if (picture.isNull()) {
        return out;
    }
    const Weighed weighed = weigh(picture);
    if (weighed.counted == 0) {
        return out;
    }
    out.colourful = weighed.chroma / weighed.counted;
    const qreal total = std::accumulate(weighed.steps.begin(), weighed.steps.end(), 0.0);
    if (total / weighed.counted < kLeast) {
        return out;
    }
    const Steps smooth = smoothed(weighed.steps);
    const int top = heaviest(smooth);
    out.first = hueAt(top);
    const int next = heaviest(smooth, top, kSecondApart);
    if (next >= 0 && smooth.at(static_cast<std::size_t>(next)) >= kSecondShare * smooth.at(static_cast<std::size_t>(top))) {
        out.second = hueAt(next);
    }
    return out;
}

} // namespace radiobox::ui
