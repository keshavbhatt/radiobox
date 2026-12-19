#include "ui/sheets/settings_sheet.h"

#include "ui/settings/settings_pages.h"

#include <QCoreApplication>

using namespace Qt::StringLiterals;

namespace radiobird::ui {

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("radiobird::ui::Settings", text);
}

constexpr int kPagesHeight = 414;

} // namespace

tk::ui::SettingsSheet* settingsSheet(QWidget* parent, const SettingsContext& context)
{
    auto* sheet = new tk::ui::SettingsSheet(parent);
    sheet->setObjectName(u"settingsSheet"_s);
    // The mock's 540 pixels: the title row and the foot take the rest.
    sheet->setPagesHeightPx(kPagesHeight);
    tk::ui::SettingsPage* playback = sheet->addPage(u"play"_s, tr("Playback"));
    tk::ui::SettingsPage* recording = sheet->addPage(u"circle-dot"_s, tr("Recording"));
    tk::ui::SettingsPage* stations = sheet->addPage(u"radio-tower"_s, tr("Stations"));
    tk::ui::SettingsPage* desktop = sheet->addPage(u"monitor-speaker"_s, tr("Desktop"));
    sheet->addAppearancePage();
    tk::ui::SettingsPage* shortcuts = sheet->addPage(u"keyboard"_s, tr("Shortcuts"));
    if (context.options != nullptr) {
        settings::fillPlayback(playback, *context.options);
        settings::fillRecording(recording, *context.options);
        settings::fillStations(stations, sheet, *context.options, context.catalogue);
        settings::fillDesktop(desktop, *context.options, context.trayAvailable);
    }
    settings::fillShortcuts(shortcuts);
    return sheet;
}

} // namespace radiobird::ui
