#pragma once

#include <QString>
#include <QStringView>

namespace radiobird::services::catalogue {

/// What a station without a picture shows: a tile in a colour of its own with its initials.
/// The same name always gives the same tile.
struct LogoFallback
{
    int hue = 0;      ///< 0 to 359, for the tile's colour in the current theme
    QString initials; ///< one or two letters, upper case; empty when the name has none (show an icon)
};

/// Initials skip the words every other station has ("Radio", "FM", "del"), as "Radio Zindagi
/// Lucknow" gives "ZL".
[[nodiscard]] LogoFallback logoFallback(QStringView name);

} // namespace radiobird::services::catalogue
