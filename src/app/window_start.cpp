#include "app/window_start.h"

#include "app/adapters/catalogue_adapter.h"
#include "app/adapters/library_adapter.h"
#include "app/adapters/media_link.h"
#include "app/adapters/options_adapter.h"
#include "app/adapters/player_adapter.h"
#include "app/adapters/player_tools_adapter.h"
#include "app/adapters/recordings_adapter.h"
#include "app/adapters/real_data.h"
#include "app/debug_hooks.h"
#include "app/start_watch.h"
#include "app/version.h"
#include "platform/media_controls.h"
#include "core/settings/settings.h"
#include "core/single_instance.h"
#include "platform/notices.h"
#include "tk/ui/style.h"
#include "ui/look.h"
#include "ui/model/fake_data.h"
#include "ui/model/fake_options.h"
#include "ui/model/fake_player_tools.h"
#include "ui/pages/favourites_page.h"
#include "ui/pages/history_page.h"
#include "ui/shell/desk.h"
#include "ui/shell/main_window.h"
#include "ui/shell/tray.h"

#include <QApplication>
#include <QFile>
#include <QJsonObject>
#include <QTimer>
#include <QGuiApplication>
#include <QStyleHints>

#include <memory>

using namespace Qt::StringLiterals;

namespace radiobox::app {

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
    // Radiobox is dark unless the desktop says it is light.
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

QString changelog()
{
    QFile file(u":/radiobox/CHANGELOG.md"_s);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

} // namespace

int runWindow(QApplication& app, bool demo, const core::SingleInstance* instance, bool autostart, const Command& command)
{
    markStart("window code");
    core::Settings settings;
    tk::ui::Config config = ui::lookConfig(settings.accent());
    config.storeTheme = [&settings](tk::ui::Theme theme) { settings.setTheme(toSetting(theme)); };
    config.storeTextSize = [&settings](qreal size) { settings.setTextSize(size); };
    tk::ui::init(app, config);
    tk::ui::setTheme(toLook(settings.theme()));
    tk::ui::setTextSize(settings.textSize());
    // Settings, Playback: "When Radiobox starts", the loudness at 50% instead of as it was left.
    if (!demo && settings.startAtHalfVolume()) {
        settings.setVolume(core::Settings::kMaxVolume / 2);
        settings.setMuted(false);
    }
    applyDebugLook();

    std::unique_ptr<ui::model::FakeData> fake;
    std::unique_ptr<ui::model::FakePlayerTools> fakeTools;
    std::unique_ptr<ui::model::FakeOptions> fakeOptions;
    std::unique_ptr<RealData> real;
    std::unique_ptr<ui::MainWindow> window;
    if (demo) {
        fake = std::make_unique<ui::model::FakeData>();
        fakeTools = std::make_unique<ui::model::FakePlayerTools>(*fake->player());
        fakeOptions = std::make_unique<ui::model::FakeOptions>();
        window = std::make_unique<ui::MainWindow>(ui::Sources{*fake->catalogue(), *fake->library(), *fake->player(),
                                                              fake->recordings(), fakeTools.get(), fakeOptions.get()});
    } else {
        real = std::make_unique<RealData>(settings);
        window = std::make_unique<ui::MainWindow>(ui::Sources{*real->catalogue(), *real->library(), *real->player(),
                                                              real->recordings(), real->tools(), real->options()});
    }
    // As the window was left: its size, and its place where the desktop lets a program choose it
    // (not on Wayland, where the desktop places windows itself).
    if (demo || !window->restoreGeometry(settings.windowGeometry())) {
        window->resize(kStartWidth, kStartHeight);
    }
    watchStart(*window);
    // Favourites open as they were last shown, as cards or as a list.
    ui::FavouritesPage* favourites = window->favouritesPage();
    favourites->setView(settings.favouritesAsList() ? ui::FavouritesPage::View::List : ui::FavouritesPage::View::Cards);
    QObject::connect(favourites, &ui::FavouritesPage::viewChosen, &settings, [&settings](ui::FavouritesPage::View view) {
        settings.setFavouritesAsList(view == ui::FavouritesPage::View::List);
    });
    // History opens on the list last shown, songs or stations.
    ui::HistoryPage* history = window->historyPage();
    history->setView(settings.historyShowsSongs() ? ui::HistoryPage::View::Songs : ui::HistoryPage::View::Stations);
    QObject::connect(history, &ui::HistoryPage::viewChanged, &settings, [&settings](ui::HistoryPage::View view) {
        settings.setHistoryShowsSongs(view == ui::HistoryPage::View::Songs);
    });

    // The desktop's media controls, on the real player only: pictures and tests stay off the bus.
    std::unique_ptr<platform::MediaControls> controls;
    std::unique_ptr<MediaLink> link;
    if (real) {
        controls = std::make_unique<platform::MediaControls>(platform::MediaControls::Identity{
            .name = platform::MediaControls::busName(QProcessEnvironment::systemEnvironment(),
                                                     QCoreApplication::applicationName()),
            .displayName = QString::fromLatin1(version::kDisplayName),
            .desktopEntry = QString::fromLatin1(version::kDesktopId)});
        // Raise brings the window back from the tray or from the small player; Quit quits even
        // when closing would only put the window in the tray.
        ui::Desk* const front = window->desk();
        link = std::make_unique<MediaLink>(*controls, *real->player(), *real->library(), *window,
                                           MediaLink::Hooks{.raise = [front] { front->raiseWindow(); },
                                                            .quit = [front] { front->quit(); }});
        controls->publish();
        platform::prepareNotices();
    }
    ui::Desk* desk = window->desk();
    desk->setHooks(ui::Desk::Hooks{
        .notify =
            [desk](const QString& title, const QString& text, bool song) {
                const platform::Notice kind = song ? platform::Notice::Song : platform::Notice::Other;
                if (!platform::showNotice(title, text, kind) && desk->tray() != nullptr) {
                    desk->tray()->showMessage(title, text);
                }
            },
        .changelog = changelog(),
        .version = QString::fromLatin1(version::kVersion)});
    // A second start brings this window back, or does what its command line asks.
    ui::model::Player& player = real ? static_cast<ui::model::Player&>(*real->player()) : *fake->player();
    if (instance != nullptr) {
        QObject::connect(instance, &core::SingleInstance::commandReceived, desk,
                         [shown = window.get(), &player](const QJsonObject& json) {
                             runCommand(Command::fromJson(json), *shown, player);
                         });
    }
    installDebugHooks(*window, fake.get());
    if (!(autostart && desk->startsInTray())) {
        window->show();
    }
    if (!command.isActivate()) {
        QTimer::singleShot(0, desk, [command, shown = window.get(), &player] { runCommand(command, *shown, player); });
    }
    if (!demo) {
        // The welcome once per profile; after it, What's new when the version changed.
        const QString version = QString::fromLatin1(version::kVersion);
        QTimer::singleShot(0, desk, [desk, &settings, version, firstRun = !settings.welcomeDone()] {
            if (firstRun) {
                settings.setWhatsNewSeen(version);
                desk->openWelcome(false);
            } else if (settings.whatsNewSeen() != version) {
                settings.setWhatsNewSeen(version);
                desk->openWhatsNew();
            }
        });
    }
    const int code = QApplication::exec();
    if (!demo) {
        settings.setWindowGeometry(window->saveGeometry());
    }
    link.reset();
    controls.reset();
    window.reset();
    return code;
}

} // namespace radiobox::app
