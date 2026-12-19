#include "ui/parts/menus.h"

#include "tk/ui/overlays.h"
#include "tk/ui/style.h"

#include <QAction>
#include <QCoreApplication>
#include <QMenu>

using namespace Qt::StringLiterals;

namespace radiobird::ui {

namespace {

constexpr int kMenuWidth = 280;

QString tr(const char* text)
{
    return QCoreApplication::translate("radiobird::ui::menus", text);
}

QAction* item(QMenu* menu, const QString& name, const QString& icon, const QString& text, const QKeySequence& key = {})
{
    QAction* action = tk::ui::addMenuItem(menu, icon, text, key);
    action->setObjectName(name);
    return action;
}

QMenu* newMenu(QWidget* parent)
{
    auto* menu = new QMenu(parent);
    menu->setMinimumWidth(tk::ui::scaled(kMenuWidth));
    return menu;
}

} // namespace

QMenu* mainMenu(QWidget* parent, bool alarmSet, const QString& alarm)
{
    QMenu* menu = newMenu(parent);
    menu->setObjectName(u"mainMenu"_s);
    item(menu, u"addStation"_s, u"plus"_s, tr("Add station..."), QKeySequence(Qt::CTRL | Qt::Key_N));
    item(menu, u"import"_s, u"download"_s, tr("Import stations..."));
    item(menu, u"export"_s, u"upload"_s, tr("Export or back up..."));
    menu->addSeparator();
    item(menu, u"alarm"_s, u"alarm-clock"_s, alarmSet ? alarm : tr("Wake me with a station..."));
    item(menu, u"smallPlayer"_s, u"picture-in-picture-2"_s, tr("Small player"), QKeySequence(Qt::CTRL | Qt::Key_M));
    menu->addSeparator();
    item(menu, u"settings"_s, u"settings"_s, tr("Settings"), QKeySequence(Qt::CTRL | Qt::Key_Comma));
    item(menu, u"shortcuts"_s, u"keyboard"_s, tr("Keyboard shortcuts"), QKeySequence(Qt::CTRL | Qt::Key_Slash));
    item(menu, u"whatsNew"_s, u"gift"_s, tr("What's new"));
    item(menu, u"report"_s, u"bug"_s, tr("Report a problem"));
    item(menu, u"moreApps"_s, u"layout-grid"_s, tr("More apps from Ktechpit"));
    item(menu, u"about"_s, u"info"_s, tr("About Radiobird"));
    menu->addSeparator();
    item(menu, u"quit"_s, u"power"_s, tr("Quit"), QKeySequence(Qt::CTRL | Qt::Key_Q));
    return menu;
}

QMenu* stationMenu(const model::Station& station, bool favourite, QWidget* parent, StationMenuPlace place)
{
    QMenu* menu = newMenu(parent);
    menu->setObjectName(u"stationMenu"_s);
    menu->setAccessibleName(station.name);
    item(menu, u"play"_s, u"play"_s, tr("Play"), QKeySequence(Qt::Key_Return));
    menu->addSeparator();
    if (place.inFavourites) {
        if (station.pinned) {
            item(menu, u"pin"_s, u"pin-off"_s, tr("Unpin"));
        } else {
            item(menu, u"pin"_s, u"pin"_s, tr("Pin to the top"));
        }
        item(menu, u"moveUp"_s, u"arrow-up"_s, tr("Move up"), QKeySequence(Qt::ALT | Qt::Key_Up));
        item(menu, u"moveDown"_s, u"arrow-down"_s, tr("Move down"), QKeySequence(Qt::ALT | Qt::Key_Down));
        item(menu, u"folder"_s, u"folder-plus"_s, tr("Move to a folder"));
        menu->addSeparator();
    }
    if (favourite) {
        item(menu, u"favourite"_s, u"heart-off"_s, tr("Remove from Favourites"), QKeySequence(Qt::CTRL | Qt::Key_D));
    } else {
        item(menu, u"favourite"_s, u"heart"_s, tr("Add to Favourites"), QKeySequence(Qt::CTRL | Qt::Key_D));
    }
    if (!place.inFavourites) {
        item(menu, u"folder"_s, u"folder-plus"_s, tr("Add to a folder"));
    }
    if (place.recording) {
        item(menu, u"record"_s, u"circle-stop"_s, tr("Stop recording"), QKeySequence(Qt::CTRL | Qt::Key_R));
    } else if (place.playing) {
        item(menu, u"record"_s, u"circle-dot"_s, tr("Record"), QKeySequence(Qt::CTRL | Qt::Key_R));
    }
    item(menu, u"wake"_s, u"alarm-clock"_s, tr("Wake me with this station..."));
    menu->addSeparator();
    item(menu, u"edit"_s, u"pencil"_s, tr("Edit..."), QKeySequence(Qt::Key_F2));
    item(menu, u"copyAddress"_s, u"copy"_s, tr("Copy station address"));
    item(menu, u"website"_s, u"external-link"_s, tr("Open its website"));
    item(menu, u"vote"_s, u"thumbs-up"_s, tr("Vote for this station"));
    if (!place.inFavourites) {
        menu->addSeparator();
        item(menu, u"hide"_s, u"ban"_s, tr("Never show this station"));
    }
    return menu;
}

QAction* menuAction(const QMenu* menu, const QString& name)
{
    for (QAction* action : menu->actions()) {
        if (action->objectName() == name) {
            return action;
        }
    }
    return nullptr;
}

} // namespace radiobird::ui
