#include "app/shell_debug.h"

#include "tk/ui/shared.h"
#include "ui/model/fake_options.h"
#include "ui/settings/hidden_sheet.h"
#include "ui/sheets/settings_sheet.h"
#include "ui/shell/desk.h"
#include "ui/shell/main_window.h"
#include "ui/shell/tray.h"
#include "ui/shell/welcome.h"

#include <QAbstractScrollArea>
#include <QMenu>
#include <QPushButton>
#include <QScrollBar>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace radiobird::app {

namespace {

/// The Settings sheet at `page`, scrolled to its end when asked.
void openSettingsAt(ui::Desk& desk, int page, bool end)
{
    tk::ui::SettingsSheet* sheet = desk.openSettings(page);
    if (!end) {
        return;
    }
    QTimer::singleShot(200, sheet, [sheet] {
        for (QAbstractScrollArea* area : sheet->findChildren<QAbstractScrollArea*>()) {
            if (area->isVisible()) {
                area->verticalScrollBar()->setValue(area->verticalScrollBar()->maximum());
            }
        }
    });
}

/// The offscreen platform has no tray; the pictures draw a desktop with one unless told.
bool g_noTray = false;

ui::model::FakeOptions* fakeOptions(ui::MainWindow& window)
{
    return qobject_cast<ui::model::FakeOptions*>(window.desk()->options());
}

} // namespace

bool openShellStep(ui::MainWindow& window, ui::model::FakeData* data, const QString& what)
{
    Q_UNUSED(data)
    ui::Desk& desk = *window.desk();
    if (what == u"welcome"_s) {
        // As the mock draws it: three styles picked.
        ui::WelcomeSheet* welcome = desk.openWelcome(true);
        for (QPushButton* chip : welcome->tastes()) {
            if (chip->text() == u"Bollywood" || chip->text() == u"Jazz" || chip->text() == u"Lo-fi") {
                chip->setChecked(true);
            }
        }
    } else if (what == u"tray"_s) {
        desk.setTrayAvailable(true);
        ui::Tray* tray = desk.tray();
        tray->fill();
        QMenu* menu = tray->menu();
        menu->adjustSize();
        const QPoint corner = window.mapToGlobal(QPoint(window.width() - menu->sizeHint().width() - 32, 32));
        menu->popup(corner);
    } else if (what == u"close"_s) {
        desk.setTrayAvailable(true);
        window.close();
    } else if (what == u"notray"_s) {
        g_noTray = true;
        desk.setTrayAvailable(false);
    } else if (what.startsWith(u"settings-"_s)) {
        desk.setTrayAvailable(!g_noTray);
        const QStringList parts = what.split(u'-');
        openSettingsAt(desk, parts.value(1).toInt(), parts.value(2) == u"end"_s);
    } else if (what == u"list-updating"_s || what == u"list-failed"_s) {
        ui::model::FakeOptions* options = fakeOptions(window);
        if (options == nullptr) {
            return false;
        }
        ui::model::StationListInfo info = options->stationList();
        info.updating = what == u"list-updating"_s;
        info.failed = what == u"list-failed"_s;
        options->setStationList(info);
    } else if (what == u"hidden"_s) {
        tk::ui::SettingsSheet* sheet = desk.openSettings(ui::StationsPage);
        if (auto* show = sheet->findChild<QPushButton*>(u"showHidden"_s)) {
            show->click();
        }
    } else if (what == u"hidden-none"_s) {
        ui::model::FakeOptions* options = fakeOptions(window);
        if (options == nullptr) {
            return false;
        }
        for (const ui::model::HiddenStation& h : options->hiddenStations()) {
            options->showStation(h.id);
        }
    } else if (what == u"shortcuts"_s) {
        desk.openShortcuts();
    } else if (what == u"whatsnew"_s) {
        desk.openWhatsNew();
    } else if (what == u"about"_s) {
        desk.openAbout();
    } else if (what == u"report"_s) {
        desk.openReport();
    } else if (what == u"moreapps"_s) {
        desk.openMoreApps();
    } else {
        return false;
    }
    return true;
}

} // namespace radiobird::app
