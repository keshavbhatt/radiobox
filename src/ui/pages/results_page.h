#pragma once

#include "ui/model/search.h"
#include "ui/model/station.h"
#include "ui/pages/page.h"

#include <QHash>
#include <QSet>

class QLabel;
class QPushButton;

namespace tk::ui {
class BusyRing;
class EmptyState;
class Icon;
} // namespace tk::ui

namespace radiobird::ui {

namespace model {
class Catalogue;
class Library;
} // namespace model

class ChoiceBox;
class FlowRow;
class RecycleList;
class StationRow;

/// The stations a search or a filter finds: the list on this computer at once, then what the
/// online list adds after a pause in typing, below the rows already shown. Filters for country,
/// language, style, quality and format, and the order.
class ResultsPage : public Page
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(ResultsPage)

public:
    /// What the line under the title says about the online list.
    enum class Online
    {
        Quiet,
        Checking,
        Found,
        Offline,
    };

    ResultsPage(model::Catalogue& catalogue, model::Library& library, QWidget* parent = nullptr);
    ~ResultsPage() override;

    /// Runs `query`: the filters show its choices.
    void setQuery(const model::SearchQuery& query);
    [[nodiscard]] const model::SearchQuery& query() const { return m_query; }
    /// The typed words, the filters kept.
    void setText(const QString& text);
    /// Opens the list of one filter, to choose from every country, language or style.
    void openChoices(model::ChoiceKind kind);
    void setPlaying(const QString& stationId);

    [[nodiscard]] QString titleText() const;
    [[nodiscard]] QString countText() const;
    [[nodiscard]] Online online() const { return m_online; }
    /// How many rows the list has: the saved list's, then those the online list added.
    [[nodiscard]] int rowCount() const;
    [[nodiscard]] model::Station stationAt(int index) const;
    /// The row at `index` while it is in sight, else null.
    [[nodiscard]] StationRow* row(int index) const;
    [[nodiscard]] RecycleList* list() const { return m_list; }
    /// Whether the list still waits for the first rows of the last search.
    [[nodiscard]] bool isReading() const { return m_reading; }
    [[nodiscard]] ChoiceBox* filter(model::ChoiceKind kind) const;
    [[nodiscard]] ChoiceBox* quality() const { return m_quality; }
    [[nodiscard]] ChoiceBox* sort() const { return m_sort; }
    [[nodiscard]] bool showsNothingFound() const;

Q_SIGNALS:
    void playRequested(const radiobird::ui::model::Station& station);
    void stationMenuRequested(const radiobird::ui::model::Station& station, QWidget* anchor, const QPoint& globalPos);
    /// "Add station by address", when nothing was found.
    void addStationRequested();
    /// A suggestion was clicked: search for it.
    void suggestionChosen(const QString& text);
    /// A row's heart: removing says so, with Undo.
    void favouriteChangeRequested(const radiobird::ui::model::Station& station, bool favourite);

private:
    QWidget* buildFilters();
    QWidget* buildHeadLine();
    void fillChoices();
    /// The filters of the query shown chosen in their boxes, each under the key its box knows it by.
    void adoptChosen();
    void run();
    void readFilters();
    /// Every filter back to "any", the words kept: from Clear filters when nothing was found.
    void clearFilters();
    void showCount();
    void setOnline(Online online, int found = 0);
    QWidget* makeRow(QWidget* parent);
    void fillRow(QWidget* widget, int index);
    void askPage(int number);
    void takeAnswer(quint64 ticket, int total, const model::Stations& stations);
    void showFirst(int total, const model::Stations& stations);
    void keepPagesNear(int number);
    void showHearts();
    void showNothing();
    /// "Did you mean" under nothing found, once the list has answered; without filters, the
    /// first spelling's stations at once, with the words as typed a click away.
    void showSuggestions(const QString& text, const QStringList& offers);
    QWidget* buildCorrection();
    /// The words as typed, after the stations of their closest spelling.
    void searchAsTyped();

    model::Catalogue& m_catalogue;
    model::Library& m_library;
    model::SearchQuery m_query;
    /// The words typed, while the rows are those of a spelling close to them that finds stations.
    QString m_typed;
    /// The listener asked for the words as typed: no spelling replaces them.
    bool m_asTyped = false;
    QString m_playing;
    /// How many stations the saved list finds, and how many of them are rows.
    int m_localCount = 0;
    int m_localRows = 0;
    model::Stations m_added;
    /// The pages of rows read, by number, and the pages asked for, by the ticket of the ask.
    QHash<int, model::Stations> m_pages;
    QHash<quint64, int> m_asked;
    QSet<int> m_asking;
    quint64 m_first = 0;
    bool m_reading = false;
    bool m_settling = false;
    Online m_online = Online::Quiet;

    QWidget* m_correction;
    QLabel* m_correctionWords;
    QPushButton* m_typedButton;
    QWidget* m_filters;
    ChoiceBox* m_country;
    ChoiceBox* m_language;
    ChoiceBox* m_style;
    ChoiceBox* m_quality;
    ChoiceBox* m_format;
    ChoiceBox* m_sort;
    QLabel* m_count;
    tk::ui::BusyRing* m_ring;
    tk::ui::Icon* m_liveIcon;
    QLabel* m_liveWords;
    QWidget* m_live;
    RecycleList* m_list;
    QWidget* m_nothingHolder;
    tk::ui::EmptyState* m_nothing = nullptr;
};

} // namespace radiobird::ui
