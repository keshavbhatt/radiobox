#pragma once

#include "app/command_line.h"

class QApplication;

namespace radiobird::core {
class SingleInstance;
}

namespace radiobird::app {

/// Sets the look up (ktechpit-style in the Stage mood, the robin's orange, the stored theme) and
/// runs the window until it closes, on the real station list, library and player, or with `demo`
/// on the invented stations of the mocks (for pictures and comparisons). Returns the event loop's
/// exit code. A second start, through `instance`, brings the window back or does what its command
/// line asks; `autostart` is a start with the computer, which stays in the tray when Settings say
/// so; `command` is what this start's command line asks, done once the window is up.
int runWindow(QApplication& app, bool demo, const core::SingleInstance* instance = nullptr, bool autostart = false,
              const Command& command = {});

} // namespace radiobird::app
