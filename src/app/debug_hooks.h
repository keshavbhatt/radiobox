#pragma once

namespace radiobox::ui {
class MainWindow;
namespace model {
class FakeData;
} // namespace model
} // namespace radiobox::ui

namespace radiobox::app {

/// RADIOBOX_DEBUG_THEME=dark|light holds a theme for grabs and checks,
/// RADIOBOX_DEBUG_DESKTOP_PT=13 stands in for the desktop's font size and
/// RADIOBOX_DEBUG_TEXT_SIZE=1.5 for the app's own text size. Call after the look is set up and
/// before the window is made. RADIOBOX_DEBUG_HARD_TEXT=1 names the invented stations in long
/// words and other scripts (FakeData).
void applyDebugLook();

/// For grabs and checks, read from the environment:
///   RADIOBOX_DEBUG_WINDOW_SIZE=1280x800   the window's size
///   RADIOBOX_DEBUG_OPEN=<step>;<step>     places and states, one after another: home, browse,
///       favourites, history, recordings, now-playing, settings, back, home:first-start,
///       home:hover, bar:<state> (see FakeData::barStates), menu:main, menu:station, wait:<ms>,
///       search:<text>, focus:search, filter:<country|language|style|quality|format>=<key>,
///       sort:open, row:hover=<i>, row:menu=<i>, online:<checking|found|offline>, setup, setup:done,
///       perf:<what> (timed steps, perf_debug.h), logo:<file> and cover:<file> (the playing
///       station's logo and the song's cover)
///   RADIOBOX_DEBUG_TIMERS=<seconds>       a count of the timers that fire (perf_debug.h)
///   RADIOBOX_DEBUG_GRAB=<file.png>        saves the window once it settles, then quits
///   RADIOBOX_DEBUG_GRAB_MS=<ms>           how long it settles (1500)
///   With real data (`data` null) the steps that set invented states do nothing.
void installDebugHooks(ui::MainWindow& window, ui::model::FakeData* data);

} // namespace radiobox::app
