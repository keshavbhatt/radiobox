#include "tk/ui/choices.h"
#include "tk/ui/shared.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "ui/model/options.h"
#include "ui/settings/settings_pages.h"
#include "ui/settings/settings_parts.h"
#include "ui/shell/shortcuts.h"

#include <QHBoxLayout>

#include <QCoreApplication>

using namespace Qt::StringLiterals;
using namespace tk::ui;
using radiobird::ui::model::Option;

namespace radiobird::ui::settings {

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("radiobird::ui::settings", text);
}

/// A line's keys in caps, a comma after each but the last, as the shortcut sheet draws them.
QWidget* capsWidget(const QStringList& caps)
{
    if (caps.size() == 1) {
        return keyCaps(caps.constFirst());
    }
    auto* holder = new QWidget;
    auto* row = new QHBoxLayout(holder);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(gap::related());
    for (qsizetype i = 0; i < caps.size(); ++i) {
        auto* pair = new QHBoxLayout;
        pair->setSpacing(gap::tight());
        pair->addWidget(keyCaps(caps.at(i), holder));
        if (i + 1 < caps.size()) {
            pair->addWidget(label(u","_s, Role::Body, Tone::Muted, holder));
        }
        row->addLayout(pair);
    }
    return holder;
}

} // namespace

void fillDesktop(SettingsPage* page, model::Options& options, bool trayAvailable)
{
    SettingsSection* window = page->addSection(tr("Window"));
    Switch* tray =
        addOptionSwitch(window, options, Option::CloseToTray, tr("Keep playing in the tray when the window is closed"));
    tray->setObjectName(u"closeToTray"_s);
    if (!trayAvailable) {
        tray->setEnabled(false);
        tray->setNote(tr("This desktop shows no tray, so closing the window quits."));
    }
    Switch* start = addOptionSwitch(window, options, Option::StartWithComputer, tr("Start with the computer"),
                                    tr("Needed for a wake-up alarm after a restart."));
    start->setObjectName(u"startWithComputer"_s);
    Switch* inTray = addOptionSwitch(window, options, Option::StartInTray, tr("Start in the tray"));
    inTray->setObjectName(u"startInTray"_s);
    const auto showStart = [start, inTray, trayAvailable] {
        const bool can = start->isChecked() && trayAvailable;
        inTray->setEnabled(can);
        inTray->setNote(can               ? QString()
                        : !trayAvailable ? tr("This desktop shows no tray.")
                                         : tr("Turn on Start with the computer first."));
    };
    showStart();
    QObject::connect(start, &Switch::toggled, inTray, showStart);

    SettingsSection* notices = page->addSection(tr("Notices"));
    addOptionSwitch(notices, options, Option::NotifySong, tr("Tell me when the song changes"));
    addOptionSwitch(notices, options, Option::NotifyRecording, tr("Tell me when a recording is saved"));

    SettingsSection* keys = page->addSection(tr("Keys that work in every app"));
    addOptionRow(keys, tr("Play or stop"), {}, keyCaps(tr("Media Play")));
    addOptionRow(keys, tr("Next favourite"), {}, keyCaps(tr("Media Next")));
}

void fillShortcuts(SettingsPage* page)
{
    for (const shortcuts::Group& group : shortcuts::table()) {
        SettingsSection* section = page->addSection(group.name);
        for (const shortcuts::Line& line : group.lines) {
            addOptionRow(section, line.text, {}, capsWidget(shortcuts::capsOf(line)));
        }
    }
}

} // namespace radiobird::ui::settings
