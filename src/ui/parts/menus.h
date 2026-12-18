#pragma once

#include "ui/model/station.h"

class QAction;
class QMenu;
class QWidget;

namespace radiobird::ui {

/// The main menu, as the mocks draw it. Each action has an object name to find it by: addStation,
/// import, export, alarm, smallPlayer, settings, shortcuts, whatsNew, report, moreApps, about, quit.
QMenu* mainMenu(QWidget* parent, bool alarmSet = false, const QString& alarm = {});

/// A station's menu outside Favourites. Object names: play, favourite, folder, record, wake, edit,
/// copyAddress, website, vote, hide.
QMenu* stationMenu(const model::Station& station, bool favourite, QWidget* parent);

/// The action of `menu` with `name`, or null.
QAction* menuAction(const QMenu* menu, const QString& name);

} // namespace radiobird::ui
