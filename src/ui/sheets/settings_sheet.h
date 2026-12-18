#pragma once

class QWidget;

namespace tk::ui {
class SettingsSheet;
} // namespace tk::ui

namespace radiobird::ui {

/// Settings, with its pages as the mocks list them: Playback, Recording, Stations, Desktop,
/// Appearance and Shortcuts. Only Appearance holds its settings yet.
tk::ui::SettingsSheet* settingsSheet(QWidget* parent);

} // namespace radiobird::ui
