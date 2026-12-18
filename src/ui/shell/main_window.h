#pragma once

#include "ui/model/station.h"

#include <QList>
#include <QWidget>

class QAbstractButton;
class QMenu;
class QStackedWidget;

namespace tk::ui {
class Rail;
} // namespace tk::ui

namespace radiobird::ui {

namespace model {
class Catalogue;
class Library;
class Player;
} // namespace model

class HomePage;
class Page;
class PlayingBar;
class TopBar;

/// What the window shows its data from: the station list, the user's own lists, and the player.
struct Sources
{
    model::Catalogue& catalogue;
    model::Library& library;
    model::Player& player;
};

/// The window: the rail of places at the left, the top bar and the place at the right, and the
/// playing bar across the bottom.
class MainWindow : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(MainWindow)

public:
    enum Place
    {
        Home,
        Browse,
        Favourites,
        History,
        Recordings,
        NowPlaying,
    };

    explicit MainWindow(const Sources& sources, QWidget* parent = nullptr);
    ~MainWindow() override;

    void openPlace(int place);
    [[nodiscard]] int currentPlace() const;
    /// Back to the place before, as Alt+Left; false when there is none.
    bool goBack();
    void toggleNowPlaying();
    void openSettings();
    QMenu* openMainMenu();
    /// The station menu of `station`, under `anchor` or else at `globalPos`.
    QMenu* openStationMenu(const model::Station& station, QWidget* anchor, const QPoint& globalPos);
    /// Below 1000 px of window at the user's text size.
    [[nodiscard]] bool isNarrow() const { return m_narrow; }

    [[nodiscard]] tk::ui::Rail* rail() const { return m_rail; }
    [[nodiscard]] TopBar* topBar() const { return m_top; }
    [[nodiscard]] PlayingBar* playingBar() const { return m_bar; }
    [[nodiscard]] HomePage* homePage() const { return m_home; }
    [[nodiscard]] Page* page(int place) const;

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void buildShortcuts();
    void wireBar();
    void showState();
    void fitWidth();

    model::Catalogue& m_catalogue;
    model::Library& m_library;
    model::Player& m_player;
    tk::ui::Rail* m_rail;
    TopBar* m_top;
    QStackedWidget* m_pages;
    HomePage* m_home;
    PlayingBar* m_bar;
    QList<QAbstractButton*> m_places;
    QList<int> m_trail;
    bool m_narrow = false;
    bool m_fitted = false;
};

} // namespace radiobird::ui
