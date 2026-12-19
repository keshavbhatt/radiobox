#pragma once

#include <QString>

namespace radiobird::platform {

/// Starts finding out, without waiting, whether the desktop has a notification service and
/// whether it reads markup in a notice's text. showNotice() does it at its first call too.
void prepareNotices();

/// A song's notice replaces the last song's on the desktop; any other stands on its own.
enum class Notice : quint8 { Song, Other };

/// A desktop notice (the song changed, a recording was saved), through the desktop's
/// notification service. Never waits on the bus. False when the desktop has none: the caller
/// shows it another way. `text` is plain text, escaped where the service reads markup.
bool showNotice(const QString& title, const QString& text, Notice kind = Notice::Other);

} // namespace radiobird::platform
