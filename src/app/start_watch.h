#pragma once

namespace radiobird::ui {
class MainWindow;
}

namespace radiobird::app {

/// RADIOBIRD_DEBUG_START=1: logs how long the start took, in ms since the program was loaded,
/// at each step ("start: window made", "start: first paint", "start: Home usable"), where Home
/// is usable once every station shelf on it shows stations. With RADIOBIRD_DEBUG_START_QUIT=1
/// the program then quits.
void markStart(const char* step);
void watchStart(ui::MainWindow& window);

} // namespace radiobird::app
