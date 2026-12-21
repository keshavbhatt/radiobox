#include "ui/sheets/settings_sheet.h"

#include "tk/ui/shared.h"
#include "ui/look.h"
#include "ui/model/options.h"
#include "ui/parts/accent_swatches.h"
#include "ui/settings/settings_pages.h"
#include "ui/settings/settings_parts.h"

#include <QCoreApplication>

using namespace Qt::StringLiterals;

namespace radiobox::ui {

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("radiobox::ui", text);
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
    tk::ui::SettingsPage* appearance = sheet->addAppearancePage();
    // Under the shared page's theme and size of text: the accent colour, which recolours the app
    // at once and is kept.
    auto* swatches = new AccentSwatches(appearance);
    appearance->sections().first()->addChoice(
        tr("Accent colour"), tr("The colour of the main buttons, of switches and of what is chosen. Robin is Radiobox's own."),
        swatches);
    model::Options* options = context.options;
    QObject::connect(swatches, &AccentSwatches::chosen, sheet, [options](const QString& key) {
        setAccent(key);
        if (options != nullptr) {
            options->setValue(model::Option::Accent, key);
        }
    });
    if (options != nullptr) {
        QObject::connect(options, &model::Options::changed, swatches, [options, swatches](model::Option option) {
            if (option == model::Option::Accent) {
                const QString key = options->value(option).toString();
                setAccent(key);
                swatches->setCurrent(key);
            }
        });
    }
    if (options != nullptr) {
        // On at first; turned off, the page keeps the window's own colour (owner, 2026-12-21).
        tk::ui::Switch* colours = settings::addOptionSwitch(
            appearance->sections().first(), *options, model::Option::CoverColours, tr("Backdrop on Now playing"),
            tr("The window takes the colours of the song's cover, or of the station's picture."));
        colours->setObjectName(u"backdrop"_s);
        // The player in the cover's colours; the rest of the app keeps the accent above (owner,
        // 2026-12-21, mocks/cover-accent.html).
        tk::ui::Switch* accent = settings::addOptionSwitch(
            appearance->sections().first(), *options, model::Option::CoverAccent, tr("Player in the cover's colours"),
            tr("Now playing, the playing bar under it, the Radiobox icon at the top of the side panel and the small player take their colour from the song's cover, "
               "or the station's picture. The rest of the app keeps the accent above."));
        accent->setObjectName(u"coverAccent"_s);
    }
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

} // namespace radiobox::ui
