#pragma once

#include "app/adapters/choice_lists.h"
#include "ui/model/sources.h"

#include <QHash>

#include <atomic>
#include <memory>
#include <optional>

class QThread;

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
    quint64 requestSearch(const ui::model::SearchQuery& query, int offset, int count, bool withCount) override;
    void dropSearches() override;
    [[nodiscard]] QStringList suggestions(const QString& text) const override;
    void searchOnline(const ui::model::SearchQuery& query) override;
    void cancelOnlineSearch() override;
    void vote(const ui::model::Station& station) override;
    void hide(const ui::model::Station& station) override;

    /// Reads the searches asked with requestSearch() from the station list in `file`, on a
    /// thread of their own, once the list is open. Without it they are read on this thread, after
    /// the event loop's turn.
    void setSearchFile(const QString& file);

    /// The country Home starts from, by its two-letter code ("IN"); the desktop's region unless
    /// set.
    void setHomeCountryCode(const QString& code);
    [[nodiscard]] QString homeCountryCode() const { return m_homeCode; }

    /// Settings, Stations, What is shown: stations that stopped answering are left out, and a
    /// station listed more than once shows once (both on by default).
    void setShownRules(bool hideDead, bool onePerStation);
    [[nodiscard]] bool hidesDead() const { return m_hideDead; }
    [[nodiscard]] bool showsOnePerStation() const { return m_onePerStation; }
    /// The styles chosen in the welcome, as keys ("lofi"): Home shows them first.
    void setTastes(const QStringList& keys);
    [[nodiscard]] QStringList tastes() const { return m_tastes; }

    /// The query as the catalogue takes it.
    [[nodiscard]] static services::catalogue::StationQuery toQuery(const ui::model::SearchQuery& query, int count,
                                                                    int offset);
    /// The query as the list on this computer takes it: a style or a language stands for all its
    /// spellings.
    [[nodiscard]] services::catalogue::StationQuery localQuery(const ui::model::SearchQuery& query, int count,
                                                               int offset) const;

private:
    [[nodiscard]] ui::model::Stations listed(services::catalogue::StationQuery query) const;
    /// The query with the shown rules of Settings.
    [[nodiscard]] services::catalogue::StationQuery ruled(services::catalogue::StationQuery query) const;

    struct Searcher;
    void startSearcher();

    /// The styles and languages offered, cleaned once from the list's tags while it stays the same.
    struct Lists
    {
        QList<choice_lists::Group> styles;
        QList<choice_lists::Group> languages;
        QHash<QString, qsizetype> styleNamed;
        QHash<QString, qsizetype> languageNamed;
    };
    const Lists& lists() const;

    services::catalogue::Catalogue& m_catalogue;
    QString m_homeCode;
    bool m_hideDead = true;
    bool m_onePerStation = true;
    QStringList m_tastes;
    QString m_searchFile;
    QThread* m_searchThread = nullptr;
    QObject* m_searchContext = nullptr;
    std::shared_ptr<Searcher> m_searcher;
    std::shared_ptr<std::atomic<quint64>> m_dropBelow = std::make_shared<std::atomic<quint64>>(0);
    quint64 m_ticket = 0;
    mutable std::optional<Lists> m_lists;
};

} // namespace radiobird::app
