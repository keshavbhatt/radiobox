#pragma once

#include <QString>

namespace radiobird::ui {
class MainWindow;
} // namespace radiobird::ui

namespace radiobird::app {

/// RADIOBIRD_DEBUG_TIMERS=<seconds>: every so many seconds, how many timer events each object of
/// the window's thread took, most first ("timers: 2.0/s QTimer(wake) in WakeWatcher"), to find
/// what wakes the app while nothing happens.
void installTimerCensus();

/// Timed steps for the speed checks (RADIOBIRD_DEBUG_OPEN=perf:<what>), each printing a "perf:"
/// line: type=<text> (typed key by key, 150 ms apart, then the time until the results show),
/// place=<0..6> (the place opened and painted), settings, theme=<light|dark>, themes=<n> (light
/// and dark in turn, then the style sheets alone), online-watch (waits up to 15 s for the online
/// list's stations and says whether the rows in sight moved), census (the object count and the
/// heap in use), trim (the heap given back, then census). False for a step it does not know.
bool openPerfStep(ui::MainWindow& window, const QString& what);

} // namespace radiobird::app
