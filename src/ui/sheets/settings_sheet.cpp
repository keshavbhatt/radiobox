#include "ui/sheets/settings_sheet.h"

#include "tk/ui/shared.h"

#include <QCoreApplication>

using namespace Qt::StringLiterals;

namespace radiobird::ui {

tk::ui::SettingsSheet* settingsSheet(QWidget* parent)
{
    const auto tr = [](const char* text) { return QCoreApplication::translate("radiobird::ui::Settings", text); };
    auto* sheet = new tk::ui::SettingsSheet(parent);
    sheet->setObjectName(u"settingsSheet"_s);
    sheet->addPage(u"play"_s, tr("Playback"));
    sheet->addPage(u"circle-dot"_s, tr("Recording"));
    sheet->addPage(u"radio-tower"_s, tr("Stations"));
    sheet->addPage(u"monitor-speaker"_s, tr("Desktop"));
    sheet->addAppearancePage();
    sheet->addPage(u"keyboard"_s, tr("Shortcuts"));
    return sheet;
}

} // namespace radiobird::ui
