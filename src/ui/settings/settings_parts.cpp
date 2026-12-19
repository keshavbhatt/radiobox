#include "ui/settings/settings_parts.h"

#include "tk/ui/choices.h"
#include "tk/ui/shared.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

using namespace tk::ui;

namespace radiobird::ui::settings {

namespace {

/// The room above and below a row's words, as the mocks give it.
constexpr int kRowPad = 4;

} // namespace

OptionRow addOptionRow(SettingsSection* section, const QString& title, const QString& note, QWidget* control)
{
    OptionRow made;
    made.row = new QWidget(section);
    auto* line = new QHBoxLayout(made.row);
    line->setContentsMargins(0, scaled(kRowPad), 0, scaled(kRowPad));
    line->setSpacing(gap::groups());
    auto* words = new QVBoxLayout;
    words->setSpacing(gap::small());
    made.title = label(title, Role::Body, Tone::Text, made.row);
    made.title->setWordWrap(true);
    words->addWidget(made.title);
    made.note = label(note, Role::Small, Tone::Muted, made.row);
    made.note->setWordWrap(true);
    made.note->setVisible(!note.isEmpty());
    words->addWidget(made.note);
    line->addLayout(words, 1);
    control->setParent(made.row);
    if (control->accessibleName().isEmpty()) {
        control->setAccessibleName(title);
    }
    control->setAccessibleDescription(note);
    line->addWidget(control, 0, Qt::AlignVCenter);
    section->addRow(made.row, title + u' ' + note);
    return made;
}

Switch* addOptionSwitch(SettingsSection* section, model::Options& options, model::Option option, const QString& title,
                        const QString& note)
{
    Switch* toggle = section->addSwitch(title, note);
    // The choice it stores, for the tests.
    toggle->setProperty("option", static_cast<int>(option));
    toggle->setChecked(options.value(option).toBool());
    QObject::connect(toggle, &Switch::toggled, &options, [&options, option](bool on) { options.setValue(option, on); });
    QObject::connect(&options, &model::Options::changed, toggle, [toggle, &options, option](model::Option changed) {
        if (changed == option && toggle->isChecked() != options.value(option).toBool()) {
            toggle->setChecked(options.value(option).toBool());
        }
    });
    return toggle;
}

} // namespace radiobird::ui::settings
