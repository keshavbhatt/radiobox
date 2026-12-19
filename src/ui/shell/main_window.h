#pragma once

#include "ui/model/search.h"
#include "ui/model/station.h"

#include <QList>
#include <QPointer>

#include <functional>
#include <QWidget>

class QAbstractButton;
class QMenu;
class QStackedWidget;

namespace tk::ui {
class Toast;
class Rail;
} // namespace tk::ui

namespace radiobox::ui {

namespace model {
class Catalogue;
class Library;
class Player;
class Options;
class PlayerTools;
class Recordings;
} // namespace model

namespace player {
class PlayerScreens;
} // namespace player

class BrowsePage;
class Desk;
class FavouritesPage;
class StationSheet;
class HistoryPage;
class RecordingsPage;
class ImportSheet;
class ImportReadSheet;
class ExportSheet;
class HomePage;
class Page;
class ResultsPage;
class PlayingBar;
class TopBar;

/// What the window shows its data from: the station list, the user's own lists, and the player.
struct Sources
{
    model::Catalogue& catalogue;
    model::Library& library;
    model::Player& player;
    /// The recordings made; none in a window that has none to show.
    model::Recordings* recordings = nullptr;
    /// The equalizer, sleep timer, alarm and visualizer; none in a window that has none to show.
    model::PlayerTools* tools = nullptr;
    /// The stored choices, for Settings, the welcome and the tray; none in a window without them.
    model::Options* options = nullptr;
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
        /// What a search or a filter finds, opened from Browse or the search: Browse stays marked.
        Results,
    };

    explicit MainWindow(const Sources& sources, QWidget* parent = nullptr);
    ~MainWindow() override;

    void openPlace(int place);
    /// Gives the keyboard to the page in sight when the window has none to give back (its last
    /// part was a note put away before the window went to the tray).
    void takeKeyboard();
    [[nodiscard]] int currentPlace() const;
    /// Back to the place before, as Alt+Left; false when there is none.
    bool goBack();
    void toggleNowPlaying();
    /// The results of `query`, opened from Browse: the search field is emptied.
    void openResults(const model::SearchQuery& query);
    /// Settings, at `page` (0 Playback, 1 Recording, ...).
    void openSettings(int page = 0);
    QMenu* openMainMenu();
    /// The station menu of `station`, under `anchor` or else at `globalPos`.
    QMenu* openStationMenu(const model::Station& station, QWidget* anchor, const QPoint& globalPos);
    /// A favourite's menu in Favourites, with pin, Move up, Move down and the folders.
    QMenu* openFavouriteMenu(const model::Station& station, QWidget* anchor, const QPoint& globalPos);
    /// Add a station, by its address.
    StationSheet* openAddStation();
    /// Edit station.
    StationSheet* openEditStation(const model::Station& station);
    ImportSheet* openImport();
    ImportReadSheet* openImportRead(const QString& path, const QString& app);
    ExportSheet* openExport();
    /// Adds or removes a favourite; a removal says so with a way back.
    void changeFavourite(const model::Station& station, bool favourite);
    /// A toast over the place, above the playing bar, as the mocks place it.
    tk::ui::Toast* toast(const QString& text, const QString& action = {}, std::function<void()> onAction = {});
    /// What went wrong, from the places' sources: a toast in the failed look, with an optional
    /// way to put it right.
    void showProblem(const QString& text, const QString& action = {}, std::function<void()> onAction = {});
    /// A recording stopped and its files are written: what was kept, with Open Recordings.
    void sayRecordingSaved(const QString& station, int files, int wholeSeconds);
    /// Below 1000 px of window at the user's text size.
    [[nodiscard]] bool isNarrow() const { return m_narrow; }

    [[nodiscard]] tk::ui::Rail* rail() const { return m_rail; }
    [[nodiscard]] TopBar* topBar() const { return m_top; }
    [[nodiscard]] PlayingBar* playingBar() const { return m_bar; }
    [[nodiscard]] HomePage* homePage() const { return m_home; }
    [[nodiscard]] model::Library& library() const { return m_library; }
    [[nodiscard]] BrowsePage* browsePage() const { return m_browse; }
    [[nodiscard]] FavouritesPage* favouritesPage() const { return m_favourites; }
    [[nodiscard]] HistoryPage* historyPage() const { return m_history; }
    [[nodiscard]] RecordingsPage* recordingsPage() const { return m_recordingsPage; }
    /// Saves the song history, or the songs History's search shows, where the listener says.
    void exportSongs();
    /// Moves a recording to the bin, with a way back.
    void removeRecording(const QString& path);
    [[nodiscard]] ResultsPage* resultsPage() const { return m_results; }
    [[nodiscard]] player::PlayerScreens* playerScreens() const { return m_screens; }
    /// The keys, the main menu's sheets, the welcome and the tray.
    [[nodiscard]] Desk* desk() const { return m_desk; }
    [[nodiscard]] Page* page(int place) const;
    /// What a sheet opens over and dims: the search bar and the place, as the mocks draw it. The
    /// rail and the playing bar stay usable.
    [[nodiscard]] QWidget* sheetHost() const { return m_ground; }

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    /// Tab goes in reading order: the rail, the top bar and the place, then the playing bar.
    bool focusNextPrevChild(bool next) override;

private:
    void buildShortcuts();
    void wireBar();
    void wireBrowse();
    void wireFavourites();
    void wireHistory();
    QMenu* buildStationMenu(const model::Station& station, bool inFavourites);
    /// The folders to put a station in, under the menu entry that opened it.
    void openFolderMenu(const model::Station& station, bool move);
    /// Asks a new folder's name; the station, if one is given, goes into it.
    void askNewFolder(const model::Station& station = {});
    /// The New folder sheet, to change a folder's name.
    void askRenameFolder(const QString& folderId);
    /// Asks, saying what happens to its stations; deleted, a toast offers Undo.
    void askDeleteFolder(const QString& folderId);
    void search(const QString& text);
    void showState();
    void fitWidth();

    model::Catalogue& m_catalogue;
    model::Library& m_library;
    model::Player& m_player;
    tk::ui::Rail* m_rail;
    TopBar* m_top;
    QWidget* m_ground = nullptr;
    QStackedWidget* m_pages;
    HomePage* m_home;
    BrowsePage* m_browse;
    FavouritesPage* m_favourites;
    HistoryPage* m_history;
    RecordingsPage* m_recordingsPage;
    model::Recordings* m_recordings;
    ResultsPage* m_results;
    PlayingBar* m_bar;
    player::PlayerScreens* m_screens = nullptr;
    Desk* m_desk = nullptr;
    QList<QAbstractButton*> m_places;
    QList<int> m_trail;
    QPointer<QWidget> m_menuAnchor;
    /// Where the last station menu was asked for, for a list it opens after it.
    QPoint m_menuAt;
    bool m_narrow = false;
    bool m_fitted = false;
};

} // namespace radiobox::ui
