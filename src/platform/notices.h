#pragma once

#include <QString>

namespace radiobird::platform {

/// A desktop notice (the song changed, a recording was saved), through the desktop's
/// notification service. False when the desktop has none: the caller shows it another way.
bool showNotice(const QString& title, const QString& text);

} // namespace radiobird::platform
