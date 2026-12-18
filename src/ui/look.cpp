#include "ui/look.h"

using namespace Qt::StringLiterals;

namespace radiobird::ui {

namespace {

// The robin's breast: the app's colour, and its lighter form on dark grounds.
constexpr QRgb kRobin = 0xE8502A;
constexpr QRgb kRobinOnDark = 0xFF7A52;

} // namespace

tk::ui::Config lookConfig()
{
    tk::ui::Config config;
    config.brand.brand = QColor::fromRgb(kRobin);
    config.brand.brandOnDark = QColor::fromRgb(kRobinOnDark);
    // Orange is near red, but errors stay red: the mocks draw them so.
    config.brand.redBrand = false;
    config.mood = tk::ui::Mood::Stage;
    config.appName = u"Radiobird"_s;
    return config;
}

} // namespace radiobird::ui
