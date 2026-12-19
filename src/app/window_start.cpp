#include "app/window_start.h"

#include "app/adapters/catalogue_adapter.h"
#include "app/adapters/library_adapter.h"
#include "app/adapters/media_link.h"
#include "app/adapters/player_adapter.h"
#include "app/adapters/player_tools_adapter.h"
#include "app/adapters/recordings_adapter.h"
#include "app/adapters/real_data.h"
#include "app/debug_hooks.h"
#include "app/version.h"
#include "platform/media_controls.h"
#include "core/settings/settings.h"
#include "tk/ui/style.h"
#include "ui/look.h"
#include "ui/model/fake_data.h"
#include "ui/model/fake_player_tools.h"
#include "ui/pages/favourites_page.h"
#include "ui/shell/main_window.h"

#include <QApplication>
#include <QGuiApplication>
#include <QStyleHints>

#include <memory>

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

int runWindow(QApplication& app, bool demo)
{
    core::Settings settings;
    tk::ui::Config config = ui::lookConfig();
    config.storeTheme = [&settings](tk::ui::Theme theme) { settings.setTheme(toSetting(theme)); };
    tk::ui::init(app, config);
    tk::ui::setTheme(toLook(settings.theme()));
    applyDebugLook();

    std::unique_ptr<ui::model::FakeData> fake;
    std::unique_ptr<ui::model::FakePlayerTools> fakeTools;
    std::unique_ptr<RealData> real;
    std::unique_ptr<ui::MainWindow> window;
    if (demo) {
        fake = std::make_unique<ui::model::FakeData>();
        fakeTools = std::make_unique<ui::model::FakePlayerTools>(*fake->player());
        window = std::make_unique<ui::MainWindow>(
            ui::Sources{*fake->catalogue(), *fake->library(), *fake->player(), fake->recordings(), fakeTools.get()});
    } else {
        real = std::make_unique<RealData>(settings);
        window = std::make_unique<ui::MainWindow>(
            ui::Sources{*real->catalogue(), *real->library(), *real->player(), real->recordings(), real->tools()});
    }
    window->resize(kStartWidth, kStartHeight);
    // Favourites open as they were last shown, as cards or as a list.
    ui::FavouritesPage* favourites = window->favouritesPage();
    favourites->setView(settings.favouritesAsList() ? ui::FavouritesPage::View::List : ui::FavouritesPage::View::Cards);
    QObject::connect(favourites, &ui::FavouritesPage::viewChosen, &settings, [&settings](ui::FavouritesPage::View view) {
        settings.setFavouritesAsList(view == ui::FavouritesPage::View::List);
    });

    // The desktop's media controls, on the real player only: pictures and tests stay off the bus.
    std::unique_ptr<platform::MediaControls> controls;
    std::unique_ptr<MediaLink> link;
    if (real) {
        controls = std::make_unique<platform::MediaControls>(platform::MediaControls::Identity{
            .name = QCoreApplication::applicationName(),
            .displayName = QString::fromLatin1(version::kDisplayName),
            .desktopEntry = QString::fromLatin1(version::kDesktopId)});
        link = std::make_unique<MediaLink>(*controls, *real->player(), *real->library(), *window);
        controls->publish();
    }
    installDebugHooks(*window, fake.get());
    window->show();
    const int code = QApplication::exec();
    link.reset();
    controls.reset();
    window.reset();
    return code;
}

} // namespace radiobird::app
