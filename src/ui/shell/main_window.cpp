#include "ui/shell/main_window.h"

#include "tk/ui/overlays.h"
#include "tk/ui/shared.h"
#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "ui/model/sources.h"
#include "ui/pages/home_page.h"
#include "ui/pages/place_pages.h"
#include "ui/parts/menus.h"
#include "ui/sheets/settings_sheet.h"
#include "ui/shell/ground.h"
#include "ui/shell/playing_bar.h"
#include "ui/shell/top_bar.h"

#include <QAbstractButton>
#include <QAction>
#include <QButtonGroup>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QShortcut>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobird::ui {

namespace {

/// Below this many px of window at the user's text size, the window folds its words away.
constexpr int kNarrowBelow = 1000;
constexpr int kTrailLength = 32;

} // namespace

MainWindow::MainWindow(const Sources& sources, QWidget* parent)
    : QWidget(parent)
    , m_catalogue(sources.catalogue)
    , m_library(sources.library)
    , m_player(sources.player)
    , m_rail(new Rail(u"Radiobird"_s, u"radio"_s, this))
    , m_top(nullptr)
    , m_pages(new QStackedWidget(this))
    , m_home(new HomePage(m_catalogue, m_library, m_pages))
    , m_bar(new PlayingBar(this))
{
    setObjectName(u"mainWindow"_s);
    setWindowTitle(u"Radiobird"_s);

    const QList<std::pair<QString, QString>> places{{u"house"_s, tr("Home")},
                                                    {u"compass"_s, tr("Browse")},
                                                    {u"heart"_s, tr("Favourites")},
                                                    {u"list-music"_s, tr("History")},
                                                    {u"disc-3"_s, tr("Recordings")}};
    for (const auto& [icon, name] : places) {
        QAbstractButton* place = m_rail->addPlace(icon, name);
        m_places << place;
        // Ctrl+1 to Ctrl+9 play the presets in this app, so the places go without them.
        place->setShortcut({});
        place->setToolTip(name);
    }
    m_rail->addStretch();
    QAbstractButton* settings = m_rail->addAction(u"settings"_s, tr("Settings"));
    settings->setToolTip(tipWithKey(tr("Settings"), QKeySequence(Qt::CTRL | Qt::Key_Comma)));

    m_pages->addWidget(m_home);
    for (const QString& title : {tr("Browse"), tr("Favourites"), tr("History"), tr("Recordings")}) {
        m_pages->addWidget(new PlacePage(title, m_pages));
    }
    auto* nowPlaying = new NowPlayingPage(m_pages);
    m_pages->addWidget(nowPlaying);

    auto* ground = new Ground(this);
    m_top = new TopBar(m_catalogue.stationCount(), ground);
    auto* main = new QVBoxLayout(ground);
    main->setContentsMargins(0, 0, 0, 0);
    main->setSpacing(0);
    main->addWidget(m_top);
    main->addWidget(m_pages, 1);

    auto* top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->setSpacing(0);
    top->addWidget(m_rail);
    top->addWidget(ground, 1);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addLayout(top, 1);
    column->addWidget(m_bar);

    connect(m_rail, &Rail::placeClicked, this, &MainWindow::openPlace);
    connect(settings, &QAbstractButton::clicked, this, &MainWindow::openSettings);
    connect(m_top, &TopBar::menuRequested, this, &MainWindow::openMainMenu);
    connect(m_top, &TopBar::backRequested, this, &MainWindow::goBack);
    connect(nowPlaying, &NowPlayingPage::backRequested, this, &MainWindow::goBack);
    connect(m_home, &HomePage::playRequested, &m_player, &model::Player::play);
    connect(m_home, &HomePage::stationMenuRequested, this, &MainWindow::openStationMenu);
    connect(m_home, &HomePage::historyRequested, this, [this] { openPlace(History); });
    connect(m_home, &HomePage::favouritesRequested, this, [this] { openPlace(Favourites); });
    connect(m_home, &HomePage::browseRequested, this, [this] { openPlace(Browse); });
    connect(m_home, &HomePage::styleRequested, this, [this] { openPlace(Browse); });
    connect(&m_library, &model::Library::favouritesChanged, this, &MainWindow::showState);
    connect(&m_catalogue, &model::Catalogue::changed, this, [this] { m_top->setStationCount(m_catalogue.stationCount()); });
    wireBar();
    buildShortcuts();
    showState();
    fitWidth();
}

MainWindow::~MainWindow() = default;

void MainWindow::wireBar()
{
    connect(&m_player, &model::Player::stateChanged, this, &MainWindow::showState);
    connect(m_bar, &PlayingBar::playOrStopRequested, &m_player, &model::Player::playOrStop);
    connect(m_bar, &PlayingBar::previousRequested, &m_player, &model::Player::playPreviousFavourite);
    connect(m_bar, &PlayingBar::nextRequested, &m_player, &model::Player::playNextFavourite);
    connect(m_bar, &PlayingBar::retryRequested, &m_player, &model::Player::retry);
    connect(m_bar, &PlayingBar::recordingToggled, &m_player, &model::Player::setRecording);
    connect(m_bar, &PlayingBar::mutedToggled, &m_player, &model::Player::setMuted);
    connect(m_bar, &PlayingBar::volumeChanged, &m_player, &model::Player::setVolume);
    connect(m_bar, &PlayingBar::nowPlayingRequested, this, &MainWindow::toggleNowPlaying);
    connect(m_bar, &PlayingBar::favouriteToggled, this, [this](bool favourite) {
        m_library.setFavourite(m_player.state().station, favourite);
    });
}

void MainWindow::buildShortcuts()
{
    const auto shortcut = [this](const QKeySequence& key, auto slot) {
        auto* s = new QShortcut(key, this);
        connect(s, &QShortcut::activated, this, slot);
    };
    shortcut(QKeySequence(Qt::CTRL | Qt::Key_K), [this] {
        m_top->search()->setFocus(Qt::ShortcutFocusReason);
        m_top->search()->selectAll();
    });
    shortcut(QKeySequence(Qt::ALT | Qt::Key_Left), [this] { goBack(); });
    shortcut(QKeySequence(Qt::Key_Back), [this] { goBack(); });
    shortcut(QKeySequence(Qt::CTRL | Qt::Key_Comma), [this] { openSettings(); });
    shortcut(QKeySequence(Qt::CTRL | Qt::Key_Q), [this] { close(); });
}

void MainWindow::showState()
{
    const model::PlayingState state = m_player.state();
    m_bar->setState(state, state.hasStation() && m_library.isFavourite(state.station.id));
    m_home->setPlaying(state.isActive() ? state.station.id : QString());
}

Page* MainWindow::page(int place) const
{
    return qobject_cast<Page*>(m_pages->widget(place));
}

int MainWindow::currentPlace() const
{
    return m_pages->currentIndex();
}

void MainWindow::openPlace(int place)
{
    if (place < 0 || place >= m_pages->count()) {
        return;
    }
    const int from = currentPlace();
    if (from != place) {
        m_trail << from;
        if (m_trail.size() > kTrailLength) {
            m_trail.removeFirst();
        }
    }
    m_pages->setCurrentIndex(place);
    if (place == NowPlaying) {
        // Now playing is no place of the rail: none is marked while it is open.
        if (QButtonGroup* group = m_places.constFirst()->group()) {
            group->setExclusive(false);
            for (QAbstractButton* b : std::as_const(m_places)) {
                b->setChecked(false);
            }
            group->setExclusive(true);
        }
    } else {
        m_rail->setCurrent(place);
    }
    m_bar->setNowPlayingOpen(place == NowPlaying);
}

bool MainWindow::goBack()
{
    if (m_trail.isEmpty()) {
        return false;
    }
    const int to = m_trail.takeLast();
    const int size = static_cast<int>(m_trail.size());
    openPlace(to);
    // Going back is no step forward: the trail loses the place just left.
    m_trail.resize(size);
    return true;
}

void MainWindow::toggleNowPlaying()
{
    if (currentPlace() == NowPlaying) {
        goBack();
    } else {
        openPlace(NowPlaying);
    }
}

void MainWindow::openSettings()
{
    SettingsSheet* sheet = settingsSheet(this);
    sheet->setAttribute(Qt::WA_DeleteOnClose);
    sheet->open(this);
}

QMenu* MainWindow::openMainMenu()
{
    QMenu* menu = mainMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    connect(menuAction(menu, u"settings"_s), &QAction::triggered, this, &MainWindow::openSettings);
    connect(menuAction(menu, u"quit"_s), &QAction::triggered, this, &QWidget::close);
    // The button stays pressed while its menu is open.
    QToolButton* button = m_top->menuButton();
    button->setDown(true);
    connect(menu, &QMenu::aboutToHide, button, [button] { button->setDown(false); });
    popUnder(menu, button);
    return menu;
}

QMenu* MainWindow::openStationMenu(const model::Station& station, QWidget* anchor, const QPoint& globalPos)
{
    const bool favourite = m_library.isFavourite(station.id);
    QMenu* menu = stationMenu(station, favourite, this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    connect(menuAction(menu, u"play"_s), &QAction::triggered, this, [this, station] { m_player.play(station); });
    connect(menuAction(menu, u"favourite"_s), &QAction::triggered, this,
            [this, station, favourite] { m_library.setFavourite(station, !favourite); });
    if (anchor != nullptr) {
        popUnder(menu, anchor);
    } else {
        menu->popup(globalPos);
    }
    return menu;
}

void MainWindow::keyPressEvent(QKeyEvent* event)
{
    // Space plays or stops wherever the focus is not a control that takes it (a field, a button).
    if (event->key() == Qt::Key_Space && event->modifiers() == Qt::NoModifier) {
        m_player.playOrStop();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    fitWidth();
}

void MainWindow::fitWidth()
{
    const bool narrow = width() / textScale() < kNarrowBelow;
    if (narrow == m_narrow && m_fitted) {
        return;
    }
    m_fitted = true;
    m_narrow = narrow;
    m_top->setNarrow(narrow);
    m_bar->setNarrow(narrow);
    for (int i = 0; i < m_pages->count(); ++i) {
        if (Page* p = page(i)) {
            p->setNarrow(narrow);
        }
    }
}

} // namespace radiobird::ui
