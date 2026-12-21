#include "ui/player/player_screens.h"

#include "tk/ui/surfaces.h"
#include "tk/ui/overlays.h"
#include "tk/ui/style.h"
#include "ui/model/player_tools.h"
#include "ui/model/sources.h"
#include "ui/parts/menus.h"
#include "ui/player/alarm_sheet.h"
#include "ui/player/cover_accent.h"
#include "ui/player/equalizer_panel.h"
#include "ui/player/full_visualizer.h"
#include "ui/player/now_playing_page.h"
#include "ui/player/player_text.h"
#include "ui/player/sleep_menu.h"
#include "ui/player/small_player.h"
#include "ui/player/visualizer_view.h"
#include "ui/shell/main_window.h"
#include "ui/shell/playing_bar.h"

#include <QAbstractButton>
#include <QAction>
#include <QClipboard>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QMenu>
#include <QPushButton>
#include <QShortcut>
#include <QToolButton>
#include <QUrl>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui::player {

namespace {

// Where the mocks open the bar's panels, in px at the base text size: their foot this far above
// the window's, their right edge this far in from it.
constexpr int kPanelFoot = 100;
constexpr int kSleepRight = 86;
constexpr int kSleepOnRight = 140;
constexpr int kSleepNarrowRight = 160;
constexpr int kEqualizerRight = 238;
constexpr int kEqualizerNarrowRight = 124;
/// A menu opened over a part stands this far above it.
constexpr int kMenuGap = 4;
constexpr int kStations = 50;

/// Player tools that do nothing, for a window given none (tests of other places).
class QuietTools : public model::PlayerTools
{
public:
    using PlayerTools::PlayerTools;
    [[nodiscard]] model::EqualizerState equalizer() const override { return m_eq; }
    void setEqualizerOn(bool on) override { m_eq.on = on; }
    void setBand(int /*band*/, int /*db*/) override {}
    void applyPreset(const QString& /*name*/) override {}
    void resetEqualizer() override {}
    void setSameLoudness(bool on) override { m_eq.sameLoudness = on; }
    [[nodiscard]] int sleepSecondsLeft() const override { return -1; }
    [[nodiscard]] int sleepMinutes() const override { return 30; }
    void startSleep(int /*minutes*/) override {}
    void stopSleep() override {}
    [[nodiscard]] model::AlarmState alarm() const override { return m_alarm; }
    void setAlarm(const model::AlarmState& alarm) override { m_alarm = alarm; }
    [[nodiscard]] QDateTime nextAlarm() const override { return {}; }
    [[nodiscard]] model::StationFacts facts() const override { return {}; }
    void chooseStream(int /*index*/) override {}
    [[nodiscard]] model::VisualizerMode visualizerMode() const override { return m_mode; }
    void setVisualizerMode(model::VisualizerMode mode) override
    {
        m_mode = mode;
        Q_EMIT visualizerModeChanged();
    }
    void setVisualizerRunning(bool running) override { m_running = running; }
    [[nodiscard]] bool isVisualizerRunning() const override { return m_running; }

private:
    model::EqualizerState m_eq;
    model::AlarmState m_alarm;
    model::VisualizerMode m_mode = model::VisualizerMode::Bars;
    bool m_running = false;
};

/// A spot at the window's foot for a menu to open over, as the mocks place the bar's menus.
QWidget* footSpot(QWidget* window, int right)
{
    auto* spot = window->findChild<QWidget*>(u"panelSpot"_s, Qt::FindDirectChildrenOnly);
    if (spot == nullptr) {
        spot = new QWidget(window);
        spot->setObjectName(u"panelSpot"_s);
        spot->setAttribute(Qt::WA_TransparentForMouseEvents);
        spot->setProperty("floating", true);
    }
    spot->setGeometry(window->width() - scaled(right) - 1, window->height() - scaled(kPanelFoot) + scaled(kMenuGap), 1, 1);
    return spot;
}

void searchWeb(const model::Song& song)
{
    QUrl search(u"https://duckduckgo.com/"_s);
    search.setQuery(u"q="_s + QString::fromLatin1(QUrl::toPercentEncoding(song.line())));
    QDesktopServices::openUrl(search);
}

} // namespace

PlayerScreens::PlayerScreens(MainWindow& window, const Sources& sources)
    : QObject(&window)
    , m_window(window)
    , m_player(sources.player)
    , m_library(sources.library)
    , m_tools(sources.tools)
{
    if (m_tools == nullptr) {
        m_ownTools = std::make_unique<QuietTools>();
        m_tools = m_ownTools.get();
    }
    m_feed = std::make_unique<VisualizerFeed>(*m_tools);
    m_full = new FullVisualizer(*m_tools, *m_feed, &window);
    m_accent = new CoverAccent(this);
    m_accent->addScope(m_full);
    connect(m_full, &FullVisualizer::leaveRequested, this, &PlayerScreens::closeFullScreen);
    connect(m_tools, &model::PlayerTools::alarmMissed, this, [this](const QDateTime& when) {
        m_window.toast(alarmMissedText(when), tr("Change"), [this] { openAlarm(); });
    });
    connect(m_tools, &model::PlayerTools::alarmRang, this, [this](const QTime& time, const QString& station, bool rampUp) {
        m_window.toast(alarmRangText(time, station, rampUp), tr("Stop"), [this] { m_player.stop(); });
    });
    window.installEventFilter(this);
    wireBar();
}

PlayerScreens::~PlayerScreens()
{
    // The views go before the feed they ask frames from.
    delete m_full;
    m_full = nullptr;
    delete m_small;
    m_small = nullptr;
}

NowPlayingPage* PlayerScreens::nowPlaying(QWidget* pages)
{
    if (m_nowPlaying != nullptr) {
        return m_nowPlaying;
    }
    m_nowPlaying = new NowPlayingPage(m_player, m_library, *m_tools, *m_feed, pages);
    m_accent->addScope(m_nowPlaying);
    connect(m_nowPlaying, &NowPlayingPage::fullScreenRequested, this, [this] { openFullScreen(); });
    connect(m_nowPlaying, &NowPlayingPage::copyRequested, this, [this](const model::Song& song) {
        QGuiApplication::clipboard()->setText(song.line());
        m_window.toast(tr("Copied %1.").arg(song.line()));
    });
    connect(m_nowPlaying, &NowPlayingPage::searchWebRequested, this, &searchWeb);
    connect(m_nowPlaying, &NowPlayingPage::websiteRequested, this, [](const model::Station& station) {
        const QUrl site(station.homepage);
        if (site.isValid() && (site.scheme() == u"https" || site.scheme() == u"http")) {
            QDesktopServices::openUrl(site);
        }
    });
    connect(m_nowPlaying, &NowPlayingPage::moreRequested, this, [this](QWidget* anchor) {
        const model::PlayingState state = m_player.state();
        QMenu* menu = m_window.openStationMenu(state.station, anchor, {});
        if (menu == nullptr || !m_window.isNarrow()) {
            return;
        }
        // The narrow page has no room for these two buttons: they lead its menu.
        QAction* first = menu->actions().value(0);
        QAction* search = addMenuItem(menu, u"search"_s, tr("Search the web"));
        menu->removeAction(search);
        search->setEnabled(!state.song.isEmpty());
        connect(search, &QAction::triggered, this, [song = state.song] { searchWeb(song); });
        menu->insertAction(first, search);
    });
    return m_nowPlaying;
}

void PlayerScreens::wireBar()
{
    PlayingBar* bar = m_window.playingBar();
    // The bar is in the cover's colour while Now playing is open over it (setNowPlayingOpen),
    // and so is the app's tile at the top of the side rail (owner, 2026-12-21).
    m_accent->addScope(bar, false);
    m_railTile = m_window.rail()->findChild<QWidget*>(u"railBrand"_s);
    if (QWidget* tile = m_railTile.data()) {
        m_accent->addScope(tile, false);
    }
    connect(bar, &PlayingBar::equalizerRequested, this, [this] {
        if (m_equalizer != nullptr) {
            m_equalizer->close();
        } else {
            openEqualizer();
        }
    });
    connect(bar, &PlayingBar::sleepTimerRequested, this, [this] { openSleepMenu(); });
    connect(bar, &PlayingBar::smallPlayerRequested, this, [this] { openSmallPlayer(); });
    connect(&m_player, &model::Player::stateChanged, this, &PlayerScreens::showState);
    connect(&m_library, &model::Library::favouritesChanged, this, &PlayerScreens::showState);
    auto* full = new QShortcut(QKeySequence(Qt::Key_F11), &m_window);
    connect(full, &QShortcut::activated, this, [this] {
        if (isFullScreen()) {
            closeFullScreen();
        } else {
            openFullScreen();
        }
    });
    showState();
}

void PlayerScreens::setNowPlayingOpen(bool open)
{
    m_accent->setActive(m_window.playingBar(), open);
    if (QWidget* tile = m_railTile.data()) {
        m_accent->setActive(tile, open);
    }
}

void PlayerScreens::showState()
{
    const model::PlayingState state = m_player.state();
    // The colour of the picture Now playing shows: the cover while a song plays.
    const bool withSong = !state.song.isEmpty() &&
                          (state.phase == model::PlayingState::Phase::Playing ||
                           state.phase == model::PlayingState::Phase::Reconnecting);
    m_accent->setArt(state.station, state.song, withSong);
    m_full->setState(state);
    if (m_small != nullptr) {
        m_small->setState(state, state.hasStation() && m_library.isFavourite(state.station.id));
        const model::Stations favourites = m_library.favourites();
        m_small->setFavouriteSteps(static_cast<int>(favourites.size()),
                                   model::favouriteStepName(favourites, state.station.id, -1),
                                   model::favouriteStepName(favourites, state.station.id, 1));
    }
}

bool PlayerScreens::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == &m_window && event->type() == QEvent::Resize) {
        placeFull();
    }
    return QObject::eventFilter(watched, event);
}

void PlayerScreens::dressMainMenu(QMenu* menu)
{
    const model::AlarmState alarm = m_tools->alarm();
    if (QAction* item = menuAction(menu, u"alarm"_s)) {
        if (alarm.enabled) {
            item->setText(alarmMenuText(alarm));
        }
        connect(item, &QAction::triggered, this, [this] { openAlarm(); });
    }
    if (QAction* item = menuAction(menu, u"smallPlayer"_s)) {
        connect(item, &QAction::triggered, this, [this] { openSmallPlayer(); });
    }
}

EqualizerPanel* PlayerScreens::equalizer() const
{
    return m_equalizer;
}

EqualizerPanel* PlayerScreens::openEqualizer()
{
    if (m_equalizer != nullptr) {
        return m_equalizer;
    }
    m_equalizer = new EqualizerPanel(*m_tools, &m_window);
    PlayingBar* bar = m_window.playingBar();
    bar->setEqualizerOpen(true);
    connect(m_equalizer, &EqualizerPanel::closed, bar, [bar] { bar->setEqualizerOpen(false); });
    m_equalizer->popUp(&m_window, m_window.isNarrow() ? kEqualizerNarrowRight : kEqualizerRight);
    return m_equalizer;
}

QMenu* PlayerScreens::openSleepMenu()
{
    QMenu* menu = sleepMenu(*m_tools, &m_window, [this] { openSleepTime(); });
    m_sleepMenu = menu;
    QAbstractButton* button = m_window.playingBar()->sleepButton();
    button->setDown(true);
    connect(menu, &QMenu::aboutToHide, button, [button] { button->setDown(false); });
    const bool on = m_tools->sleepSecondsLeft() >= 0;
    const int right = m_window.isNarrow() ? kSleepNarrowRight : on ? kSleepOnRight : kSleepRight;
    popOver(menu, footSpot(&m_window, right));
    return menu;
}

SleepTimeSheet* PlayerScreens::openSleepTime()
{
    auto* sheet = new SleepTimeSheet(*m_tools, &m_window);
    sheet->open(m_window.sheetHost());
    sheet->minutes()->setFocus(Qt::OtherFocusReason);
    sheet->minutes()->selectAll();
    return sheet;
}

AlarmSheet* PlayerScreens::openAlarm(const model::Station& station)
{
    model::Stations choices = m_library.favourites();
    const model::Station playing = m_player.state().station;
    model::Stations more = m_library.recentlyPlayed(kStations);
    more << playing;
    for (const model::Station& s : std::as_const(more)) {
        if (s.isValid() && std::none_of(choices.cbegin(), choices.cend(),
                                        [&s](const model::Station& c) { return c.id == s.id; })) {
            choices << s;
        }
    }
    auto* sheet = new AlarmSheet(*m_tools, choices, station, &m_window);
    connect(sheet, &AlarmSheet::set, this, [this](const model::AlarmState& alarm) {
        m_window.toast(alarmSetText(alarm), tr("Change"), [this] { openAlarm(); });
    });
    connect(sheet, &AlarmSheet::turnedOff, this, [this] { m_window.toast(tr("The alarm is off.")); });
    sheet->open(m_window.sheetHost());
    return sheet;
}

void PlayerScreens::placeFull()
{
    m_full->setGeometry(m_window.rect());
}

bool PlayerScreens::isFullScreen() const
{
    return m_full->isVisible();
}

void PlayerScreens::openFullScreen(bool fillScreen)
{
    if (isFullScreen()) {
        return;
    }
    if (m_tools->visualizerMode() == model::VisualizerMode::Off) {
        m_tools->setVisualizerMode(model::VisualizerMode::Bars);
    }
    // Esc leaves the full screen, not Now playing under it.
    if (m_nowPlaying != nullptr) {
        if (auto* back = m_nowPlaying->findChild<QPushButton*>(u"back"_s)) {
            back->setShortcut({});
        }
    }
    m_stateBeforeFull = m_window.windowState();
    placeFull();
    m_full->setState(m_player.state());
    m_full->raise();
    m_full->show();
    if (m_nowPlaying != nullptr) {
        m_nowPlaying->visualizer()->setCovered(true);
    }
    if (fillScreen) {
        m_window.setWindowState(m_stateBeforeFull | Qt::WindowFullScreen);
    }
}

void PlayerScreens::closeFullScreen()
{
    if (!isFullScreen()) {
        return;
    }
    m_full->hide();
    if (m_nowPlaying != nullptr) {
        m_nowPlaying->visualizer()->setCovered(false);
    }
    if (m_window.windowState().testFlag(Qt::WindowFullScreen) && !m_stateBeforeFull.testFlag(Qt::WindowFullScreen)) {
        m_window.setWindowState(m_stateBeforeFull);
    }
    if (m_nowPlaying != nullptr) {
        if (auto* back = m_nowPlaying->findChild<QPushButton*>(u"back"_s)) {
            back->setShortcut(QKeySequence(Qt::Key_Escape));
        }
        if (m_window.currentPlace() == MainWindow::NowPlaying) {
            m_nowPlaying->fullScreenButton()->setFocus(Qt::OtherFocusReason);
        }
    }
}

SmallPlayer* PlayerScreens::openSmallPlayer()
{
    if (m_small == nullptr) {
        m_small = new SmallPlayer(&m_window);
        m_accent->addScope(m_small);
        connect(m_small, &SmallPlayer::playOrStopRequested, &m_player, &model::Player::playOrStop);
        connect(m_small, &SmallPlayer::previousRequested, &m_player, &model::Player::playPreviousFavourite);
        connect(m_small, &SmallPlayer::nextRequested, &m_player, &model::Player::playNextFavourite);
        connect(m_small, &SmallPlayer::favouriteToggled, this,
                [this](bool favourite) { m_window.changeFavourite(m_player.state().station, favourite); });
        connect(m_small, &SmallPlayer::stopRecordingRequested, this, [this] { m_player.setRecording(false); });
        connect(m_small, &SmallPlayer::backRequested, this, &PlayerScreens::backToWindow);
    }
    closeFullScreen();
    showState();
    // At the window's lower right corner, where the bar's button was.
    const QRect from = m_window.frameGeometry();
    m_small->adjustSize();
    m_small->move(from.right() - m_small->width(), from.bottom() - m_small->height());
    m_small->show();
    m_small->raise();
    m_small->activateWindow();
    m_window.hide();
    return m_small;
}

void PlayerScreens::backToWindow()
{
    if (m_small != nullptr && m_small->isVisible()) {
        // hide(), not close(): closing it is what brought us here.
        m_small->hide();
    }
    m_window.show();
    m_window.raise();
    m_window.activateWindow();
}

} // namespace radiobox::ui::player
