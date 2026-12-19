#include "journey_app.h"

#include "app/adapters/catalogue_adapter.h"
#include "app/adapters/library_adapter.h"
#include "app/adapters/options_adapter.h"
#include "app/adapters/player_adapter.h"
#include "app/adapters/player_tools_adapter.h"
#include "app/adapters/recordings_adapter.h"
#include "core/app_paths.h"
#include "tk/ui/style.h"
#include "ui/model/sources.h"
#include "ui/pages/favourites_page.h"
#include "ui/shell/desk.h"

#include <QDir>
#include <QFile>
#include <QTest>
#include <QTimer>

using namespace Qt::StringLiterals;
using namespace radiobird;

namespace journey {

namespace {

tk::ui::Theme toLook(core::Settings::Theme theme)
{
    switch (theme) {
    case core::Settings::Theme::Light:
        return tk::ui::Theme::Light;
    case core::Settings::Theme::Dark:
    case core::Settings::Theme::System:
        break;
    }
    return tk::ui::Theme::Dark;
}

} // namespace

QString shotsDir()
{
    return qEnvironmentVariable("RADIOBIRD_JOURNEY_SHOTS");
}

bool wantsReal()
{
    return qEnvironmentVariable("RADIOBIRD_JOURNEY_DATA", u"real"_s) == u"real" && App::hasCatalogue();
}

bool keysOnly()
{
    return qEnvironmentVariable("RADIOBIRD_JOURNEY_INPUT") == u"keys";
}

bool App::hasCatalogue()
{
    return QFile::exists(QDir(core::paths::dataDir()).filePath(u"catalogue.sqlite"_s));
}

void App::wipeProfile()
{
    QFile::remove(core::paths::settingsFile());
    QDir data(core::paths::dataDir());
    const auto files = data.entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& name : files) {
        if (name.startsWith(u"catalogue"_s)) {
            continue;
        }
        QFileInfo info(data.filePath(name));
        if (info.isDir()) {
            QDir(info.filePath()).removeRecursively();
        } else {
            QFile::remove(info.filePath());
        }
    }
    QDir(core::paths::cacheDir()).removeRecursively();
    QDir(QDir::home().filePath(u"Music"_s)).removeRecursively();
    QDir(qEnvironmentVariable("XDG_DATA_HOME") + u"/Trash"_s).removeRecursively();
}

App::App(bool demo, bool firstStart)
{
    if (!firstStart) {
        m_settings.setWelcomeDone(true);
        m_settings.setWhatsNewSeen(u"0.1.0"_s);
    }
    tk::ui::setTheme(toLook(m_settings.theme()));
    tk::ui::setTextSize(m_settings.textSize());
    using ui::Sources;
    if (demo) {
        m_fake = std::make_unique<ui::model::FakeData>();
        m_fakeTools = std::make_unique<ui::model::FakePlayerTools>(*m_fake->player());
        m_fakeOptions = std::make_unique<ui::model::FakeOptions>();
        m_window = std::make_unique<ui::MainWindow>(Sources{*m_fake->catalogue(), *m_fake->library(),
                                                            *m_fake->player(), m_fake->recordings(),
                                                            m_fakeTools.get(), m_fakeOptions.get()});
    } else {
        m_real = std::make_unique<app::RealData>(m_settings);
        m_window = std::make_unique<ui::MainWindow>(Sources{*m_real->catalogue(), *m_real->library(),
                                                            *m_real->player(), m_real->recordings(),
                                                            m_real->tools(), m_real->options()});
    }
    m_window->resize(1280, 800);
    ui::FavouritesPage* favourites = m_window->favouritesPage();
    favourites->setView(m_settings.favouritesAsList() ? ui::FavouritesPage::View::List
                                                      : ui::FavouritesPage::View::Cards);
    QObject::connect(favourites, &ui::FavouritesPage::viewChosen, &m_settings, [this](ui::FavouritesPage::View view) {
        m_settings.setFavouritesAsList(view == ui::FavouritesPage::View::List);
    });
    ui::Desk* desk = m_window->desk();
    desk->setHooks(ui::Desk::Hooks{.notify = {}, .changelog = {}, .version = u"0.1.0"_s});
    m_window->show();
    m_window->activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
    if (firstStart) {
        // The demo's options say the welcome was done: there it is asked for.
        QTimer::singleShot(0, desk, [this, desk, demo] {
            m_settings.setWhatsNewSeen(u"0.1.0"_s);
            desk->openWelcome(demo);
        });
    }
}

App::~App()
{
    m_window.reset();
    m_real.reset();
}

int App::favouriteCount() const
{
    const radiobird::ui::model::Library* library =
        m_fake != nullptr ? static_cast<const radiobird::ui::model::Library*>(m_fake->library()) : m_real->library();
    return static_cast<int>(library->favourites().size());
}

void App::forgetFavourites()
{
    radiobird::ui::model::Library* library =
        m_fake != nullptr ? static_cast<radiobird::ui::model::Library*>(m_fake->library()) : m_real->library();
    const auto kept = library->favourites();
    for (const auto& station : kept) {
        library->setPinned(station, false);
        library->setFavourite(station, false);
    }
    QCoreApplication::processEvents();
}

} // namespace journey
