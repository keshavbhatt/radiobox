#pragma once

class QApplication;

namespace radiobird::app {

/// Sets the look up (ktechpit-style in the Stage mood, the robin's orange, the stored theme) and
/// runs the window until it closes, on the real station list, library and player, or with `demo`
/// on the invented stations of the mocks (for pictures and comparisons). Returns the event loop's
/// exit code.
int runWindow(QApplication& app, bool demo);

} // namespace radiobird::app
