#pragma once

#include <QImage>

#include <optional>

namespace radiobox::ui {

/// The colours a picture gives the player: its accent and its backdrop read them the same way,
/// so the two always agree.
struct PictureHues
{
    /// The picture's hue (0 to 359); none for a picture with next to no colour (black and white,
    /// grey), which then gives none of its own.
    std::optional<int> first;
    /// A second hue of its own, well apart from the first and with a good share of its weight;
    /// none when the picture has one hue only.
    std::optional<int> second;
    /// How colourful the picture is on the whole: the mean of saturation times value, 0 to 1.
    qreal colourful = 0;
};

/// One formula for every picture: each pixel's hue counts by the cube of how colourful it is
/// (saturation times value), in 36 steps round the wheel, each step with half its neighbours'.
/// The cube lets a small vivid part outweigh a large dull one (a red title on a brown cover),
/// while a cover muted all over (a sage green) still gives its own hue. Read at 64 px or less:
/// a larger picture is made that small first, as thin lettering keeps its colour at 64.
[[nodiscard]] PictureHues pictureHues(const QImage& picture);

/// The side pictures are read at for their hues.
inline constexpr int kPictureHueSide = 64;

} // namespace radiobox::ui
