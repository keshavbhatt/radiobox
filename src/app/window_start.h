#pragma once

class QApplication;

namespace radiobird::app {

/// Sets the look up (ktechpit-style in the Stage mood, the robin's orange, the stored theme) and
/// runs the window until it closes. The window shows the fake data of ui/model until the
/// services are joined to it. Returns the event loop's exit code.
int runWindow(QApplication& app);

} // namespace radiobird::app
