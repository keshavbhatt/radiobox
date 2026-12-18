#pragma once

#include <QStringView>

#include <array>

/// Every settings key, once. Defaults are in the table in settings.cpp.
namespace radiobird::core::keys {

inline constexpr QStringView kTheme = u"appearance/theme";
inline constexpr QStringView kShowOtherApps = u"appearance/showOtherApps";
inline constexpr QStringView kVolume = u"player/volume";
inline constexpr QStringView kWhatsNewSeen = u"app/whatsNewSeen";

inline constexpr std::array kAll{kTheme, kShowOtherApps, kVolume, kWhatsNewSeen};

} // namespace radiobird::core::keys
