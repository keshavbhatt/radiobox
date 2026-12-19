#pragma once

#include <QString>

namespace radiobird::ui {
class MainWindow;
namespace model {
class FakeData;
}
} // namespace radiobird::ui

namespace radiobird::app {

/// RADIOBIRD_DEBUG_OPEN steps for the window's place on the desktop, as `shell:<what>`:
/// welcome, tray (the tray's menu, drawn in the window's top right corner), close (the window
/// closed with a tray: the note), notray (no tray), settings-<page> (0 to 5) and settings-<page>-end
/// (scrolled to the end), list-updating, list-failed, hidden (the hidden stations), shortcuts,
/// whatsnew, about, report, moreapps; folder-menu=<row> (a favourite's Move to a folder),
/// new-folder, hist-more, clear-songs, clear-stations, copy-song (the first song's Copy),
/// delete-recording (the first file's Delete). False for a step it does not know.
bool openShellStep(ui::MainWindow& window, ui::model::FakeData* data, const QString& what);

} // namespace radiobird::app
