#pragma once

#include "ui/model/sources.h"

namespace radiobird::services::catalogue {
class Catalogue;
struct StationQuery;
} // namespace radiobird::services::catalogue

namespace radiobird::app {

/// The station list the interface sees, over the catalogue service: its local copy answers at
/// once, the online list is asked on top for searches. Answers empty until the copy is open.
class CatalogueAdapter : public ui::model::Catalogue
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(CatalogueAdapter)

public:
    explicit CatalogueAdapter(services::catalogue::Catalogue& catalogue, QObject* parent = nullptr);
    ~CatalogueAdapter() override;

    [[nodiscard]] int stationCount() const override;
    [[nodiscard]] QString homeCountry() const override;
    [[nodiscard]] ui::model::Stations popularIn(const QString& country, int count) const override;
    [[nodiscard]] ui::model::Stations trending(int count) const override;
    [[nodiscard]] QList<ui::model::Style> topStyles(int count) const override;
    [[nodiscard]] ui::model::Stations topVoted(int count) const override;
    [[nodiscard]] QList<ui::model::Choice> choices(ui::model::ChoiceKind kind, int count = -1) const override;
    [[nodiscard]] int choiceCount(ui::model::ChoiceKind kind) const override;
    [[nodiscard]] ui::model::Stations search(const ui::model::SearchQuery& query, int count,
                                             int offset = 0) const override;
    [[nodiscard]] int searchCount(const ui::model::SearchQuery& query) const override;
    [[nodiscard]] QStringList suggestions(const QString& text) const override;
    void searchOnline(const ui::model::SearchQuery& query) override;
    void cancelOnlineSearch() override;
    void vote(const ui::model::Station& station) override;
    void hide(const ui::model::Station& station) override;

    /// The country Home starts from, by its two-letter code ("IN"); the desktop's region unless
    /// set.
    void setHomeCountryCode(const QString& code);
    [[nodiscard]] QString homeCountryCode() const { return m_homeCode; }

    /// The query as the catalogue takes it.
    [[nodiscard]] static services::catalogue::StationQuery toQuery(const ui::model::SearchQuery& query, int count,
                                                                    int offset);

private:
    [[nodiscard]] ui::model::Stations listed(const services::catalogue::StationQuery& query) const;

    services::catalogue::Catalogue& m_catalogue;
    QString m_homeCode;
};

} // namespace radiobird::app
