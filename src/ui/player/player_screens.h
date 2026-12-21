#pragma once

#include "ui/model/station.h"

#include <QObject>
#include <QPointer>

#include <memory>

class QMenu;
class QWidget;

namespace radiobox::ui {
class MainWindow;
struct Sources;
namespace model {
class Library;
class Player;
class PlayerTools;
} // namespace model
} // namespace radiobox::ui

namespace radiobox::ui::player {

class AlarmSheet;
class CoverAccent;
class EqualizerPanel;
class FullVisualizer;
class NowPlayingPage;
class SleepTimeSheet;
class SmallPlayer;
class VisualizerFeed;

/// The player's screens in the window: Now playing, the visualizer full screen, the equalizer,
/// the sleep timer, the alarm and the small player, joined to the playing bar, the main menu and
/// the keys (F11, and the bar's own).
class PlayerScreens : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(PlayerScreens)

public:
    /// Made by the window while it builds itself; a window given no player tools gets ones that do
    /// nothing.
    PlayerScreens(MainWindow& window, const Sources& sources);
    ~PlayerScreens() override;

    /// Now playing, made once, for the window's pages.
    NowPlayingPage* nowPlaying(QWidget* pages);
    [[nodiscard]] NowPlayingPage* nowPlayingPage() const { return m_nowPlaying; }
    [[nodiscard]] model::PlayerTools& tools() const { return *m_tools; }
    [[nodiscard]] model::Player& player() const { return m_player; }

    /// The alarm's entry of the main menu: its time and days while set; it and Small player act.
    void dressMainMenu(QMenu* menu);

    EqualizerPanel* openEqualizer();
    [[nodiscard]] EqualizerPanel* equalizer() const;
    QMenu* openSleepMenu();
    SleepTimeSheet* openSleepTime();
    /// Wake me with a station; with a station, that one is chosen.
    AlarmSheet* openAlarm(const model::Station& station = {});

    /// The visualizer full screen. `fillScreen` puts the window in full screen too (not in grabs).
    void openFullScreen(bool fillScreen = true);
    void closeFullScreen();
    [[nodiscard]] bool isFullScreen() const;
    [[nodiscard]] FullVisualizer* fullScreen() const { return m_full; }

    /// The small player in place of the window; back() returns.
    SmallPlayer* openSmallPlayer();
    void backToWindow();
    [[nodiscard]] SmallPlayer* smallPlayer() const { return m_small; }
    /// The player in the cover's colours (Settings, Appearance).
    [[nodiscard]] CoverAccent* coverAccent() const { return m_accent; }
    /// The playing bar takes the cover's colour only while Now playing is open over it.
    void setNowPlayingOpen(bool open);

    [[nodiscard]] VisualizerFeed* feed() const { return m_feed.get(); }

private:
    void wireBar();
    void showState();
    void placeFull();
    bool eventFilter(QObject* watched, QEvent* event) override;

    MainWindow& m_window;
    model::Player& m_player;
    model::Library& m_library;
    std::unique_ptr<model::PlayerTools> m_ownTools;
    model::PlayerTools* m_tools;
    std::unique_ptr<VisualizerFeed> m_feed;
    NowPlayingPage* m_nowPlaying = nullptr;
    CoverAccent* m_accent = nullptr;
    /// The app's tile at the top of the side rail: in the cover's colour with the bar.
    QPointer<QWidget> m_railTile;
    FullVisualizer* m_full = nullptr;
    QPointer<EqualizerPanel> m_equalizer;
    QPointer<QMenu> m_sleepMenu;
    SmallPlayer* m_small = nullptr;
    Qt::WindowStates m_stateBeforeFull;
};

} // namespace radiobox::ui::player
