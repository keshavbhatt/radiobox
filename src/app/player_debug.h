#pragma once

#include <QString>

class QWidget;

namespace radiobird::ui {
class MainWindow;
} // namespace radiobird::ui

namespace radiobird::app {

/// The player's screens for pictures (RADIOBIRD_DEBUG_OPEN=player:<what>), on the demo's player
/// tools: play-id:<station id>[:<name>] (any player), nosong, viz-bars, viz-wave, viz-mirror,
/// viz-glow, viz-off, viz-stats (frames and paints a second, on standard error), recording, streams, full, rest, eq, eq-custom, eq-off, sleep, sleep-on, sleep-other,
/// alarm, alarm-set, alarm-on, alarm-change, small, small-back, full-leave, minimise, restore.
/// False for a name it does not know.
bool openPlayerStep(ui::MainWindow& window, const QString& what);

/// The window a picture is taken of: the small player while it stands in for the window.
QWidget* playerGrabTarget(ui::MainWindow& window);

} // namespace radiobird::app
