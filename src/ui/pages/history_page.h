#pragma once

#include "ui/model/sources.h"
#include "ui/pages/page.h"

#include <QHash>
#include <QSet>

#include <optional>
#include <utility>

class QLineEdit;
class QPushButton;
class QToolButton;
class QVBoxLayout;

namespace tk::ui {
class EmptyState;
class SegmentBox;
} // namespace tk::ui

namespace radiobox::ui {

class RecycleList;
class SongRow;
class StationRow;

/// History: the songs the stations named, so a tune heard an hour ago can be found again, and
/// the stations played, with when and for how long. Both group by day, newest first.
class HistoryPage : public Page
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(HistoryPage)

public:
    enum class View
    {
        Songs,
        Stations,
    };

    HistoryPage(model::Library& library, model::Player& player, QWidget* parent = nullptr);
    ~HistoryPage() override;

    void setNarrow(bool narrow) override;
    [[nodiscard]] View view() const { return m_view; }
    void setView(View view);
    /// Only the songs `station` played (Now playing's Show all), with a button beside the views to
    /// show every station's again; an invalid station shows every station's.
    void showStation(const model::Station& station);
    [[nodiscard]] const model::Station& station() const { return m_station; }
    [[nodiscard]] QPushButton* stationButton() const { return m_stationButton; }
    /// What Export saves the songs of: the station shown, or every station.
    [[nodiscard]] QString exportStation() const { return m_shown.songs ? m_shown.station : QString(); }
    [[nodiscard]] QLineEdit* searchBox() const { return m_search; }
    [[nodiscard]] QList<SongRow*> songRows() const;
    [[nodiscard]] QList<StationRow*> stationRows() const;
    [[nodiscard]] bool isEmpty() const;
    void openMoreMenu();
    /// What Export saves: the songs the search shown finds, all of them without one.
    [[nodiscard]] QString exportSearch() const { return m_shown.songs ? m_shown.search : QString(); }
    /// What a search that finds nothing says, or nothing while the list shows rows.
    [[nodiscard]] tk::ui::EmptyState* nothingFound() const { return m_nothing; }
    /// The save window's title: the whole history, or "Save the 2 songs shown".
    [[nodiscard]] QString exportTitle() const;

    /// How many songs or station plays are read at a time.
    static constexpr int kPage = 200;

    /// "21:00 · 15 min", "since 21:15" while it plays, "21:30 · 1 h 10 min".
    [[nodiscard]] static QString playedText(const model::StationPlay& play, bool playing);
    /// "Today", "Yesterday", else the day's name and date.
    [[nodiscard]] static QString dayText(const QDate& day, const QDate& today);

Q_SIGNALS:
    void playRequested(const radiobox::ui::model::Station& station);
    void stationMenuRequested(const radiobox::ui::model::Station& station, QWidget* anchor, const QPoint& globalPos);
    void favouriteChangeRequested(const radiobox::ui::model::Station& station, bool favourite);
    void copyRequested(const radiobox::ui::model::Song& song);
    void searchWebRequested(const radiobox::ui::model::Song& song);
    void exportRequested();
    void clearSongsRequested();
    void clearStationsRequested();
    void browseRequested();
    /// Stations or Songs is shown now, by a click or by setView().
    void viewChanged(radiobox::ui::HistoryPage::View view);

private:
    /// What the list shows, row by row: a day's heading, or a song or station played.
    struct Entry
    {
        int kind = 0;
        int item = -1;
        QString day;
    };
    /// A reading of the list: its rows, and the plays read so far, a page at a time.
    struct Shown
    {
        bool songs = true;
        QString search;
        /// The station the songs are narrowed to, by its id; empty for every station.
        QString station;
        QList<Entry> entries;
        int count = 0;
        QHash<int, model::SongPlay> songPlays;
        QHash<int, model::StationPlay> stationPlays;
        QSet<int> pagesAsked;
    };

    void rebuild();
    void takeDays(quint64 ticket, const QList<model::HistoryDay>& days);
    void takePage(quint64 ticket, const QList<model::SongPlay>& songs, const QList<model::StationPlay>& stations);
    void askPage(Shown& shown, int page);
    void swapIn();
    void showCount();
    [[nodiscard]] bool hasItem(int item) const;
    QWidget* makeRow(int kind, QWidget* parent);
    void fillRow(QWidget* row, int index);
    void fitSearch();
    void showNothingFound();

    model::Library& m_library;
    model::Player& m_player;
    View m_view = View::Stations;
    bool m_none = false;
    QLineEdit* m_search;
    QToolButton* m_searchButton;
    QPushButton* m_export;
    QToolButton* m_more;
    QPushButton* m_clear;
    tk::ui::SegmentBox* m_views;
    QWidget* m_list;
    RecycleList* m_rows;
    /// What the list shows, and the next reading while the pages in sight are read for it.
    Shown m_shown;
    std::optional<Shown> m_next;
    quint64 m_daysTicket = 0;
    /// The pages asked for, by ticket: for the next reading (true) or the one shown.
    QHash<quint64, std::pair<int, bool>> m_pageTickets;
    QSet<int> m_nextWaiting;
    bool m_known = false;
    QWidget* m_reading = nullptr;
    QHash<const QWidget*, int> m_itemOf;
    tk::ui::EmptyState* m_empty;
    tk::ui::EmptyState* m_emptyStations;
    model::Station m_station;
    QPushButton* m_stationButton;
    /// A search that finds nothing, said in words with the way on.
    QWidget* m_nothingHolder;
    tk::ui::EmptyState* m_nothing = nullptr;
};

} // namespace radiobox::ui
