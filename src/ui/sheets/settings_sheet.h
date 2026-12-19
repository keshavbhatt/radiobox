#pragma once

#include "tk/ui/shared.h"

#include <QList>

class QWidget;

namespace radiobird::ui {

namespace model {
class Catalogue;
class Options;
} // namespace model

/// What the Settings pages show and change.
struct SettingsContext
{
    model::Options* options = nullptr;
    model::Catalogue* catalogue = nullptr;
    /// The desktop shows a tray: without one, closing the window quits.
    bool trayAvailable = true;
};

/// The pages of Settings, as the mocks list them.
enum SettingsPageIndex
{
    PlaybackPage,
    RecordingPage,
    StationsPage,
    DesktopPage,
    AppearancePage,
    ShortcutsPage,
};

/// Settings: Playback, Recording, Stations, Desktop, Appearance and Shortcuts. Every control
/// stores its choice through `context.options` as it changes; without options the pages are
/// empty but for Appearance.
tk::ui::SettingsSheet* settingsSheet(QWidget* parent, const SettingsContext& context = {});

} // namespace radiobird::ui
