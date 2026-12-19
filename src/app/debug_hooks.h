#pragma once

namespace radiobird::ui {
class MainWindow;
namespace model {
class FakeData;
} // namespace model
} // namespace radiobird::ui

namespace radiobird::app {

/// RADIOBIRD_DEBUG_THEME=dark|light holds a theme for grabs and checks. Call after the look is
/// set up and before the window is made.
void applyDebugLook();

/// For grabs and checks, read from the environment:
///   RADIOBIRD_DEBUG_WINDOW_SIZE=1280x800   the window's size
///   RADIOBIRD_DEBUG_OPEN=<step>;<step>     places and states, one after another: home, browse,
///       favourites, history, recordings, now-playing, settings, back, home:first-start,
///       home:hover, bar:<state> (see FakeData::barStates), menu:main, menu:station, wait:<ms>,
///       search:<text>, focus:search, filter:<country|language|style|quality|format>=<key>,
///       sort:open, row:hover=<i>, row:menu=<i>, online:<checking|found|offline>
///   RADIOBIRD_DEBUG_GRAB=<file.png>        saves the window once it settles, then quits
///   RADIOBIRD_DEBUG_GRAB_MS=<ms>           how long it settles (1500)
///   With real data (`data` null) the steps that set invented states do nothing.
void installDebugHooks(ui::MainWindow& window, ui::model::FakeData* data);

} // namespace radiobird::app
