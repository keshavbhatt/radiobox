#pragma once

#include "app/adapters/choice_lists.h"
#include "ui/model/sources.h"

#include <QHash>

#include <atomic>
#include <functional>
#include <memory>

class QThread;

namespace radiobox::services::catalogue {
class Catalogue;
struct StationQuery;
} // namespace radiobox::services::catalogue

namespace radiobox::app {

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
    [[nodiscard]] bool isSettingUp() const override;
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
    void requestSuggestions(const QString& text) override;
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
    [[nodiscard]] QString homeCountryCode() const override { return m_homeCode; }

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
    /// The query as the list on this computer takes it: a style, a language or a format stands for
    /// all its spellings.
    [[nodiscard]] services::catalogue::StationQuery localQuery(const ui::model::SearchQuery& query, int count,
                                                               int offset) const;

    /// The rules of Settings and Home that what the list shows depends on.
    struct Rules
    {
        QString homeCode;
        bool hideDead = true;
        bool onePerStation = true;
    };

    /// What the places show of the list as a whole (Home's shelves, Browse, the filters' lists,
    /// the count in the search field), read at once on the searches' thread whenever the list or
    /// the rules change, so a getter never reads the list.
    struct Overview
    {
        int stations = 0;
        ui::model::Stations popular;
        ui::model::Stations trending;
        ui::model::Stations topVoted;
        QList<ui::model::Choice> countries;
        /// Formats listed two ways ("AAC", "AAC+") are one, under the key with more stations.
        QList<ui::model::Choice> formats;
        /// Every key of a format (as the list spells it) by any of its keys or its label.
        QHash<QString, QStringList> formatKeys;
        /// The styles and languages offered, cleaned from the list's tags.
        QList<choice_lists::Group> styles;
        QList<choice_lists::Group> languages;
        QHash<QString, qsizetype> styleNamed;
        QHash<QString, qsizetype> languageNamed;
    };
    /// How many stations each list of the overview keeps.
    static constexpr int kOverviewStations = 24;
    [[nodiscard]] static Overview readOverview(const services::catalogue::CatalogueReader& reader,
                                               const Rules& rules);
    [[nodiscard]] const Overview& overview() const { return *m_overview; }
    /// Whether the overview of the list as it is now has come.
    [[nodiscard]] bool hasOverview() const { return m_overviewShown == m_overviewAsked && m_overviewAsked > 0; }

private:
    [[nodiscard]] ui::model::Stations listed(services::catalogue::StationQuery query) const;
    /// The query with the shown rules of Settings.
    [[nodiscard]] services::catalogue::StationQuery ruled(services::catalogue::StationQuery query) const;
    [[nodiscard]] Rules rules() const { return {m_homeCode, m_hideDead, m_onePerStation}; }

    struct Searcher;
    void startSearcher();
    /// Runs `work` with the reader of the searches' thread there, or with the window's reader after
    /// the event loop's turn when that thread has none.
    void onReader(std::function<void(const services::catalogue::CatalogueReader&)> work);
    /// Reads the overview again; changed() follows when it comes.
    void refresh();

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
    /// Votes sent and not yet answered: station id -> name.
    QHash<QString, QString> m_votes;
    std::shared_ptr<const Overview> m_overview = std::make_shared<Overview>();
    quint64 m_overviewAsked = 0;
    quint64 m_overviewShown = 0;
};

} // namespace radiobox::app
