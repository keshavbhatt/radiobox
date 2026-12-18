#include "app/window_start.h"

#include "app/debug_hooks.h"
#include "core/settings/settings.h"
#include "tk/ui/style.h"
#include "ui/look.h"
#include "ui/model/fake_data.h"
#include "ui/shell/main_window.h"

#include <QApplication>
#include <QGuiApplication>
#include <QStyleHints>

namespace radiobird::app {

namespace {

// The window as the mocks draw it.
constexpr int kStartWidth = 1280;
constexpr int kStartHeight = 800;

tk::ui::Theme toLook(core::Settings::Theme theme)
{
    switch (theme) {
    case core::Settings::Theme::Light:
        return tk::ui::Theme::Light;
    case core::Settings::Theme::Dark:
        return tk::ui::Theme::Dark;
    case core::Settings::Theme::System:
        break;
    }
    // Radiobird is dark unless the desktop says it is light.
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Unknown ? tk::ui::Theme::Dark
                                                                                    : tk::ui::Theme::System;
}

core::Settings::Theme toSetting(tk::ui::Theme theme)
{
    switch (theme) {
    case tk::ui::Theme::Light:
        return core::Settings::Theme::Light;
    case tk::ui::Theme::Dark:
        return core::Settings::Theme::Dark;
    case tk::ui::Theme::System:
        break;
    }
    return core::Settings::Theme::System;
}

} // namespace

int runWindow(QApplication& app)
{
    core::Settings settings;
    tk::ui::Config config = ui::lookConfig();
    config.storeTheme = [&settings](tk::ui::Theme theme) { settings.setTheme(toSetting(theme)); };
    tk::ui::init(app, config);
    tk::ui::setTheme(toLook(settings.theme()));
    applyDebugLook();

    ui::model::FakeData data;
    ui::MainWindow window(ui::Sources{*data.catalogue(), *data.library(), *data.player()});
    window.resize(kStartWidth, kStartHeight);
    installDebugHooks(window, data);
    window.show();
    return QApplication::exec();
}

} // namespace radiobird::app
