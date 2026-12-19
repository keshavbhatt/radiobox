#pragma once

#include "ui/model/search.h"
#include "ui/model/station.h"
#include "ui/pages/page.h"

class QPushButton;

namespace radiobird::ui {

namespace model {
class Catalogue;
} // namespace model

class FlowRow;
class Shelf;

/// Browse: ways in for someone who does not know what to type. Styles as tiles, the countries and
/// languages with the most stations, and the stations with the most votes.
class BrowsePage : public Page
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(BrowsePage)

public:
    explicit BrowsePage(model::Catalogue& catalogue, QWidget* parent = nullptr);
    ~BrowsePage() override;

    void setNarrow(bool narrow) override;
    void setPlaying(const QString& stationId);
    [[nodiscard]] Shelf* styles() const { return m_styles; }
    [[nodiscard]] Shelf* topVoted() const { return m_topVoted; }

Q_SIGNALS:
    /// A style, a country or a language was chosen: its stations.
    void choiceRequested(radiobird::ui::model::ChoiceKind kind, const QString& key, const QString& label);
    /// "All 420 styles" and the like: every choice of that kind.
    void allRequested(radiobird::ui::model::ChoiceKind kind);
    /// "Show all" beside Top voted.
    void topVotedRequested();
    void playRequested(const radiobird::ui::model::Station& station);
    void stationMenuRequested(const radiobird::ui::model::Station& station, QWidget* anchor, const QPoint& globalPos);

protected:
    void fitColumns() override;

private:
    void rebuild();
    QWidget* chipSection(const QString& title, model::ChoiceKind kind, FlowRow** row, QPushButton** link);
    void fillChips(FlowRow* row, model::ChoiceKind kind, int count, bool withCounts);

    model::Catalogue& m_catalogue;
    Shelf* m_styles;
    FlowRow* m_countries = nullptr;
    FlowRow* m_languages = nullptr;
    QPushButton* m_allCountries = nullptr;
    QPushButton* m_allLanguages = nullptr;
    Shelf* m_topVoted;
};

} // namespace radiobird::ui
