#pragma once

#include "ui/sheets/settings_sheet.h"

#include <QDateTime>
#include <QString>

#include <array>

namespace tk::ui {
class SettingsPage;
} // namespace tk::ui

namespace radiobird::ui::settings {

void fillPlayback(tk::ui::SettingsPage* page, model::Options& options);
void fillRecording(tk::ui::SettingsPage* page, model::Options& options);
/// Stations, with "Show them" opening the hidden stations over `sheet`.
void fillStations(tk::ui::SettingsPage* page, tk::ui::Sheet* sheet, model::Options& options,
                  model::Catalogue* catalogue);
void fillDesktop(tk::ui::SettingsPage* page, model::Options& options, bool trayAvailable);
/// The keys, from the table that sets them.
void fillShortcuts(tk::ui::SettingsPage* page);

/// "updated today at 08:10", "updated yesterday at 21:00", "updated on 16 December at 08:10".
[[nodiscard]] QString updatedWords(const QDateTime& at, const QDateTime& now);

/// The recording name patterns the Name files list offers, with their names.
struct NamePattern
{
    QString pattern;
    QString name;
};
[[nodiscard]] QList<NamePattern> namePatterns();

/// The song history lengths the list offers, in days.
inline constexpr std::array kKeepSongsChoices{7, 14, 30};

} // namespace radiobird::ui::settings
