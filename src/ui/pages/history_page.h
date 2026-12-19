#pragma once

#include "ui/model/sources.h"
#include "ui/pages/page.h"

#include <QHash>

class QLineEdit;
class QPushButton;
class QToolButton;
class QVBoxLayout;

namespace tk::ui {
class EmptyState;
class SegmentBox;
} // namespace tk::ui

namespace radiobird::ui {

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
    [[nodiscard]] QLineEdit* searchBox() const { return m_search; }
    [[nodiscard]] QList<SongRow*> songRows() const;
    [[nodiscard]] QList<StationRow*> stationRows() const;
    [[nodiscard]] bool isEmpty() const;
    void openMoreMenu();

    /// "21:00 · 15 min", "since 21:15" while it plays, "21:30 · 1 h 10 min".
    [[nodiscard]] static QString playedText(const model::StationPlay& play, bool playing);
    /// "Today", "Yesterday", else the day's name and date.
    [[nodiscard]] static QString dayText(const QDate& day, const QDate& today);

Q_SIGNALS:
    void playRequested(const radiobird::ui::model::Station& station);
    void stationMenuRequested(const radiobird::ui::model::Station& station, QWidget* anchor, const QPoint& globalPos);
    void favouriteChangeRequested(const radiobird::ui::model::Station& station, bool favourite);
    void copyRequested(const radiobird::ui::model::Song& song);
    void searchWebRequested(const radiobird::ui::model::Song& song);
    void exportRequested();
    void clearSongsRequested();
    void clearStationsRequested();
    void browseRequested();

private:
    void rebuild();
    void fillSongs(const QString& search);
    void fillStations(const QString& search);
    QWidget* makeRow(int kind, QWidget* parent);
    void fillRow(QWidget* row, int index);
    void fitSearch();

    model::Library& m_library;
    model::Player& m_player;
    View m_view = View::Songs;
    bool m_none = false;
    QLineEdit* m_search;
    QToolButton* m_searchButton;
    QPushButton* m_export;
    QToolButton* m_more;
    QPushButton* m_clear;
    tk::ui::SegmentBox* m_views;
    QWidget* m_list;
    RecycleList* m_rows;
    /// What the list shows, row by row: a day's heading, or a song or station of the lists below.
    struct Entry
    {
        int kind = 0;
        int item = -1;
        QString day;
    };
    QList<Entry> m_entries;
    QList<model::SongPlay> m_songs;
    QList<model::StationPlay> m_stations;
    QHash<const QWidget*, int> m_itemOf;
    tk::ui::EmptyState* m_empty;
};

} // namespace radiobird::ui
