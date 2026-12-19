#pragma once

class QApplication;

namespace radiobird::core {
class SingleInstance;
}

namespace radiobird::app {

/// Sets the look up (ktechpit-style in the Stage mood, the robin's orange, the stored theme) and
/// runs the window until it closes, on the real station list, library and player, or with `demo`
/// on the invented stations of the mocks (for pictures and comparisons). Returns the event loop's
/// exit code. A second start, through `instance`, brings the window back; `autostart` is a start
/// with the computer, which stays in the tray when Settings say so.
int runWindow(QApplication& app, bool demo, const core::SingleInstance* instance = nullptr, bool autostart = false);

} // namespace radiobird::app
