#pragma once

#include "ui/model/options.h"

#include <QString>

class QLabel;
class QWidget;

namespace tk::ui {
class SettingsSection;
class Switch;
} // namespace tk::ui

namespace radiobird::ui::settings {

/// A row of a Settings page as the mocks draw it: the setting's name, and under it what it does,
/// at the left; its control at the right, in the middle of the row.
struct OptionRow
{
    QWidget* row = nullptr;
    QLabel* title = nullptr;
    QLabel* note = nullptr;
};

OptionRow addOptionRow(tk::ui::SettingsSection* section, const QString& title, const QString& note, QWidget* control);

/// A switch that stores `option` as it is turned, and follows it when it changes elsewhere.
tk::ui::Switch* addOptionSwitch(tk::ui::SettingsSection* section, model::Options& options, model::Option option,
                                const QString& title, const QString& note = {});

} // namespace radiobird::ui::settings
