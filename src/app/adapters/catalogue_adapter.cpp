#include "app/adapters/catalogue_adapter.h"

#include "app/adapters/convert.h"
#include "core/db/connection.h"
#include "services/catalogue/catalogue.h"
#include "services/catalogue/catalogue_reader.h"

#include <QHash>
#include <QThread>
#include <QLocale>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace radiobox::app {

namespace cat = services::catalogue;
using ui::model::ChoiceKind;
using ui::model::Stations;

namespace {

QString labelOf(ChoiceKind kind, const cat::Facet& facet)
{
    switch (kind) {
    case ChoiceKind::Country:
        return convert::countryName(facet.key, facet.label);
    case ChoiceKind::Language:
    case ChoiceKind::Style:
        return convert::capitalised(facet.label);
    case ChoiceKind::Format:
        break;
    }
    return convert::codecName(facet.label);
}

} // namespace

CatalogueAdapter::CatalogueAdapter(cat::Catalogue& catalogue, QObject* parent)
    : ui::model::Catalogue(parent)
    , m_catalogue(catalogue)
    , m_homeCode(QLocale::territoryToCode(QLocale::system().territory()))
{
    // What the places show is read again, away from the window, and changed() follows.
    connect(&m_catalogue, &cat::Catalogue::ready, this, &CatalogueAdapter::refresh);
    connect(&m_catalogue, &cat::Catalogue::stationsChanged, this, &CatalogueAdapter::refresh);
    connect(&m_catalogue, &cat::Catalogue::voted, this, [this](const QString& uuid, bool ok, bool answered) {
        if (const QString name = m_votes.take(uuid); !name.isEmpty()) {
            Q_EMIT voteAnswered(name, ok, answered);
        }
    });
    connect(&m_catalogue, &cat::Catalogue::hiddenChanged, this, &CatalogueAdapter::refresh);
    connect(&m_catalogue, &cat::Catalogue::liveSearchStarted, this, &CatalogueAdapter::onlineSearchStarted);
    connect(&m_catalogue, &cat::Catalogue::liveSearchUnavailable, this, &CatalogueAdapter::onlineSearchUnavailable);
    connect(&m_catalogue, &cat::Catalogue::liveSearchFinished, this,
            [this](const QString& text, const QStringList& added) {
                if (!m_catalogue.isReady()) {
                    Q_EMIT onlineSearchFinished(text, {});
                    return;
                }
                onReader([this, text, added](const cat::CatalogueReader& reader) {
                    Stations found;
                    for (const cat::Station& s : reader.stations(added)) {
                        ui::model::Station station = convert::toModel(s);
                        station.isNew = true;
                        found << station;
                    }
                    QMetaObject::invokeMethod(
                        this, [this, text, found] { Q_EMIT onlineSearchFinished(text, found); }, Qt::QueuedConnection);
                });
            });
    if (m_catalogue.isReady()) {
        refresh();
    }
}

/// The searches' own connection to the list, used on their thread alone.
struct CatalogueAdapter::Searcher
{
    std::unique_ptr<core::db::Connection> connection;
    std::unique_ptr<cat::CatalogueReader> reader;
};

CatalogueAdapter::~CatalogueAdapter()
{
    if (m_searchThread != nullptr) {
        m_dropBelow->store(m_ticket);
        QMetaObject::invokeMethod(
            m_searchContext,
            [searcher = m_searcher] {
                searcher->reader.reset();
                searcher->connection.reset();
            },
            // Closed on its own thread before that thread stops.
            Qt::BlockingQueuedConnection);
        m_searchThread->quit();
        m_searchThread->wait();
    }
}

void CatalogueAdapter::setSearchFile(const QString& file)
{
    m_searchFile = file;
    if (m_catalogue.isReady()) {
        startSearcher();
    } else {
        connect(&m_catalogue, &cat::Catalogue::ready, this, &CatalogueAdapter::startSearcher, Qt::SingleShotConnection);
    }
}

void CatalogueAdapter::startSearcher()
{
    // The catalogue may keep its list elsewhere this session (its usual file could not be used).
    if (!m_catalogue.databasePath().isEmpty()) {
        m_searchFile = m_catalogue.databasePath();
    }
    if (m_searchThread != nullptr || m_searchFile.isEmpty()) {
        return;
    }
    m_searcher = std::make_shared<Searcher>();
    m_searchThread = new QThread(this);
    m_searchThread->setObjectName(u"searches"_s);
    m_searchContext = new QObject;
    m_searchContext->moveToThread(m_searchThread);
    connect(m_searchThread, &QThread::finished, m_searchContext, &QObject::deleteLater);
    m_searchThread->start(QThread::LowPriority);
    QMetaObject::invokeMethod(
        m_searchContext,
        [searcher = m_searcher, file = m_searchFile] {
            auto connection = std::make_unique<core::db::Connection>();
            if (!connection->open(file)) {
                return;
            }
            searcher->reader = std::make_unique<cat::CatalogueReader>(*connection);
            searcher->connection = std::move(connection);
        },
        Qt::QueuedConnection);
}

void CatalogueAdapter::onReader(std::function<void(const cat::CatalogueReader&)> work)
{
    if (m_searchContext == nullptr && !m_searchFile.isEmpty() && m_catalogue.isReady()) {
        startSearcher();
    }
    if (m_searchContext == nullptr) {
        QMetaObject::invokeMethod(
            this,
            [this, work = std::move(work)] {
                if (m_catalogue.isReady()) {
                    work(m_catalogue.reader());
                }
            },
            Qt::QueuedConnection);
        return;
    }
    QMetaObject::invokeMethod(
        m_searchContext,
        [this, searcher = m_searcher, work = std::move(work)] {
            if (searcher->reader) {
                work(*searcher->reader);
                return;
            }
            // The thread could not open the list: the window's reader, after its turn.
            QMetaObject::invokeMethod(
                this,
                [this, work] {
                    if (m_catalogue.isReady()) {
                        work(m_catalogue.reader());
                    }
                },
                Qt::QueuedConnection);
        },
        Qt::QueuedConnection);
}

void CatalogueAdapter::refresh()
{
    if (!m_catalogue.isReady()) {
        return;
    }
    const quint64 asked = ++m_overviewAsked;
    onReader([this, asked, rules = rules()](const cat::CatalogueReader& reader) {
        auto made = std::make_shared<const Overview>(readOverview(reader, rules));
        QMetaObject::invokeMethod(
            this,
            [this, asked, made] {
                // An older answer that comes late is not shown over a newer one.
                if (asked < m_overviewShown) {
                    return;
                }
                m_overviewShown = asked;
                m_overview = made;
                Q_EMIT changed();
            },
            Qt::QueuedConnection);
    });
}

quint64 CatalogueAdapter::requestSearch(const ui::model::SearchQuery& query, int offset, int count, bool withCount)
{
    const quint64 ticket = ++m_ticket;
    // No words and no filter is every station, in the order chosen ("All stations", and
    // Show all beside Top voted and Trending worldwide).
    const cat::StationQuery asked = ruled(localQuery(query, count, offset));
    if (m_searchContext == nullptr) {
        QMetaObject::invokeMethod(
            this,
            [this, ticket, asked, withCount] {
                if (ticket <= m_dropBelow->load()) {
                    return;
                }
                const bool read = m_catalogue.isReady();
                Q_EMIT searchAnswered(ticket,
                                      !withCount ? -1
                                      : read     ? m_catalogue.reader().count(asked)
                                                 : 0,
                                      read ? listed(asked) : Stations());
            },
            Qt::QueuedConnection);
        return ticket;
    }
    QMetaObject::invokeMethod(
        m_searchContext,
        [this, searcher = m_searcher, drop = m_dropBelow, ticket, asked, withCount] {
            if (ticket <= drop->load()) {
                return;
            }
            int total = withCount ? 0 : -1;
            Stations found;
            if (searcher->reader) {
                if (withCount) {
                    total = searcher->reader->count(asked);
                }
                for (const cat::Station& s : searcher->reader->search(asked)) {
                    found << convert::toModel(s);
                }
            }
            QMetaObject::invokeMethod(
                this,
                [this, ticket, total, found] {
                    if (ticket > m_dropBelow->load()) {
                        Q_EMIT searchAnswered(ticket, total, found);
                    }
                },
                Qt::QueuedConnection);
        },
        Qt::QueuedConnection);
    return ticket;
}

void CatalogueAdapter::dropSearches()
{
    m_dropBelow->store(m_ticket);
}

void CatalogueAdapter::setHomeCountryCode(const QString& code)
{
    if (code != m_homeCode) {
        m_homeCode = code;
        refresh();
    }
}

int CatalogueAdapter::stationCount() const
{
    return overview().stations;
}

bool CatalogueAdapter::isSettingUp() const
{
    return m_catalogue.isSettingUp();
}

QString CatalogueAdapter::homeCountry() const
{
    return convert::countryName(m_homeCode);
}

cat::StationQuery CatalogueAdapter::toQuery(const ui::model::SearchQuery& query, int count, int offset)
{
    cat::StationQuery q;
    q.text = query.text.trimmed();
    q.countryCode = query.country;
    q.language = query.language;
    q.tag = query.style;
    q.codec = query.format;
    q.minBitrate = query.minBitrate;
    q.limit = count;
    q.offset = offset;
    switch (query.sort) {
    case ui::model::Sort::Popular:
        // With words typed, the best matches first, then the most played.
        q.sort = q.text.isEmpty() ? cat::Sort::Popular : cat::Sort::Relevance;
        break;
    case ui::model::Sort::Votes:
        q.sort = cat::Sort::Votes;
        break;
    case ui::model::Sort::Name:
        q.sort = cat::Sort::Name;
        break;
    case ui::model::Sort::Trending:
        q.sort = cat::Sort::Trending;
        break;
    }
    return q;
}

void CatalogueAdapter::setShownRules(bool hideDead, bool onePerStation)
{
    if (hideDead != m_hideDead || onePerStation != m_onePerStation) {
        m_hideDead = hideDead;
        m_onePerStation = onePerStation;
        refresh();
    }
}

void CatalogueAdapter::setTastes(const QStringList& keys)
{
    if (keys != m_tastes) {
        m_tastes = keys;
        Q_EMIT changed();
    }
}

cat::StationQuery CatalogueAdapter::ruled(cat::StationQuery query) const
{
    query.hideDead = m_hideDead;
    query.onePerStation = m_onePerStation;
    return query;
}

cat::StationQuery CatalogueAdapter::localQuery(const ui::model::SearchQuery& query, int count, int offset) const
{
    cat::StationQuery q = toQuery(query, count, offset);
    const Overview& known = overview();
    const auto spellings = [](const QList<choice_lists::Group>& groups, const QHash<QString, qsizetype>& named,
                              const QString& asked) {
        const auto at = named.constFind(asked.toLower());
        return at == named.cend() ? QStringList{asked} : groups.at(*at).keys;
    };
    if (!q.tag.isEmpty()) {
        q.tags = spellings(known.styles, known.styleNamed, q.tag);
        q.tag.clear();
    }
    if (!q.language.isEmpty()) {
        q.languages = spellings(known.languages, known.languageNamed, q.language);
        q.language.clear();
    }
    if (!q.codec.isEmpty()) {
        q.codecs = known.formatKeys.value(q.codec.toUpper(), {q.codec});
        q.codec.clear();
    }
    return q;
}

CatalogueAdapter::Overview CatalogueAdapter::readOverview(const cat::CatalogueReader& reader, const Rules& rules)
{
    Overview made;
    const auto listed = [&reader, &rules](cat::StationQuery q) {
        q.hideDead = rules.hideDead;
        q.onePerStation = rules.onePerStation;
        q.limit = kOverviewStations;
        Stations out;
        for (const cat::Station& s : reader.search(q)) {
            out << convert::toModel(s);
        }
        return out;
    };
    // What a search with no words and no filter can find: duplicates merged, hidden and
    // long-dead stations left out, as search itself does.
    cat::StationQuery all = toQuery({}, 0, 0);
    all.hideDead = rules.hideDead;
    all.onePerStation = rules.onePerStation;
    made.stations = reader.count(all);
    if (!rules.homeCode.isEmpty()) {
        cat::StationQuery q;
        q.countryCode = rules.homeCode;
        q.sort = cat::Sort::Popular;
        made.popular = listed(q);
    }
    cat::StationQuery trending;
    trending.sort = cat::Sort::Trending;
    made.trending = listed(trending);
    cat::StationQuery votes;
    votes.sort = cat::Sort::Votes;
    made.topVoted = listed(votes);

    const QList<cat::Facet> countries = reader.facets(cat::schema::FacetKind::Country, -1);
    for (const cat::Facet& facet : countries) {
        const QString label = labelOf(ChoiceKind::Country, facet);
        if (!label.isEmpty()) {
            made.countries << ui::model::Choice{.key = facet.key, .label = label, .count = facet.count};
        }
    }
    // Formats listed two ways ("AAC", "AAC+") are one choice, under the key with more stations,
    // and a search for it finds them all.
    QHash<QString, qsizetype> seen;
    for (const cat::Facet& facet : reader.facets(cat::schema::FacetKind::Codec, -1)) {
        const QString label = labelOf(ChoiceKind::Format, facet);
        if (label.isEmpty()) {
            continue;
        }
        if (const auto at = seen.constFind(label); at != seen.cend()) {
            made.formats[*at].count += facet.count;
        } else {
            seen.insert(label, made.formats.size());
            made.formats << ui::model::Choice{.key = facet.key, .label = label, .count = facet.count};
        }
        made.formatKeys[label.toUpper()] << facet.key;
    }
    for (const ui::model::Choice& format : std::as_const(made.formats)) {
        const QStringList keys = made.formatKeys.value(format.label.toUpper());
        for (const QString& key : keys) {
            made.formatKeys.insert(key.toUpper(), keys);
        }
    }

    const QList<cat::Facet> languages = reader.facets(cat::schema::FacetKind::Language, -1);
    const QSet<QString> places = choice_lists::placeNames(countries, reader.stateNames());
    // A style needs some stations to be one; fewer in a small list, as a test's.
    const int least =
        std::clamp(made.stations / choice_lists::kStationsPerLeast, 1, choice_lists::kLeastStationsForStyle);
    made.styles = choice_lists::styles(reader.facets(cat::schema::FacetKind::Tag, -1), languages, places, least);
    made.languages =
        choice_lists::languages(languages, places, std::min(least, choice_lists::kLeastStationsForLanguage));
    // Asked for by its key, its name as shown, or one of its spellings: a tile names it as shown.
    const auto index = [](const QList<choice_lists::Group>& groups, QHash<QString, qsizetype>& named) {
        for (qsizetype i = 0; i < groups.size(); ++i) {
            for (const QString& key : groups.at(i).keys) {
                named.insert(key, i);
            }
        }
        for (qsizetype i = 0; i < groups.size(); ++i) {
            named.insert(groups.at(i).label.toLower(), i);
            named.insert(groups.at(i).key, i);
        }
    };
    index(made.styles, made.styleNamed);
    index(made.languages, made.languageNamed);
    return made;
}

Stations CatalogueAdapter::listed(cat::StationQuery query) const
{
    Stations out;
    if (!m_catalogue.isReady()) {
        return out;
    }
    query = ruled(query);
    for (const cat::Station& s : m_catalogue.reader().search(query)) {
        out << convert::toModel(s);
    }
    return out;
}

Stations CatalogueAdapter::popularIn(const QString& country, int count) const
{
    // Home's country is the one read ahead; another is not asked for.
    if (country != homeCountry()) {
        return {};
    }
    return overview().popular.mid(0, count);
}

Stations CatalogueAdapter::trending(int count) const
{
    return overview().trending.mid(0, count);
}

Stations CatalogueAdapter::topVoted(int count) const
{
    return overview().topVoted.mid(0, count);
}

QList<ui::model::Style> CatalogueAdapter::topStyles(int count) const
{
    QList<ui::model::Style> out;
    QList<ui::model::Choice> styles = choices(ChoiceKind::Style, -1);
    // The styles chosen in the welcome first, in the list's order, then the most common.
    const auto key = [](const ui::model::Choice& c) { return c.key.toLower().remove(u'-').remove(u' '); };
    std::ranges::stable_partition(styles, [&](const ui::model::Choice& c) {
        return std::ranges::any_of(m_tastes, [&](const QString& t) { return QString(t).remove(u' ') == key(c); });
    });
    for (const ui::model::Choice& choice : std::as_const(styles)) {
        if (out.size() >= count) {
            break;
        }
        out << ui::model::Style{.name = choice.label, .hue = -1};
    }
    return out;
}

QList<ui::model::Choice> CatalogueAdapter::choices(ChoiceKind kind, int count) const
{
    const Overview& known = overview();
    if (kind == ChoiceKind::Style || kind == ChoiceKind::Language) {
        QList<ui::model::Choice> out;
        const QList<choice_lists::Group>& groups = kind == ChoiceKind::Style ? known.styles : known.languages;
        for (const choice_lists::Group& group : groups) {
            if (count >= 0 && out.size() >= count) {
                break;
            }
            out << ui::model::Choice{.key = group.key, .label = group.label, .count = group.count};
        }
        return out;
    }
    const QList<ui::model::Choice>& all = kind == ChoiceKind::Country ? known.countries : known.formats;
    return count >= 0 ? all.mid(0, count) : all;
}

int CatalogueAdapter::choiceCount(ChoiceKind kind) const
{
    const Overview& known = overview();
    switch (kind) {
    case ChoiceKind::Style:
        return static_cast<int>(known.styles.size());
    case ChoiceKind::Language:
        return static_cast<int>(known.languages.size());
    case ChoiceKind::Country:
        return static_cast<int>(known.countries.size());
    case ChoiceKind::Format:
        break;
    }
    return static_cast<int>(known.formats.size());
}

Stations CatalogueAdapter::search(const ui::model::SearchQuery& query, int count, int offset) const
{
    return listed(localQuery(query, count, offset));
}

int CatalogueAdapter::searchCount(const ui::model::SearchQuery& query) const
{
    if (!m_catalogue.isReady()) {
        return 0;
    }
    return m_catalogue.reader().count(ruled(localQuery(query, 0, 0)));
}

QStringList CatalogueAdapter::suggestions(const QString& text) const
{
    return m_catalogue.isReady() ? m_catalogue.reader().suggestions(text) : QStringList();
}

void CatalogueAdapter::requestSuggestions(const QString& text)
{
    if (!m_catalogue.isReady()) {
        QMetaObject::invokeMethod(
            this, [this, text] { Q_EMIT suggestionsAnswered(text, {}); }, Qt::QueuedConnection);
        return;
    }
    onReader([this, text](const cat::CatalogueReader& reader) {
        const QStringList offers = reader.suggestions(text);
        QMetaObject::invokeMethod(
            this, [this, text, offers] { Q_EMIT suggestionsAnswered(text, offers); }, Qt::QueuedConnection);
    });
}

void CatalogueAdapter::searchOnline(const ui::model::SearchQuery& query)
{
    if (query.text.trimmed().isEmpty()) {
        m_catalogue.cancelLiveSearch();
        return;
    }
    m_catalogue.searchLive(ruled(toQuery(query, cat::Catalogue::kLiveLimit, 0)));
}

void CatalogueAdapter::cancelOnlineSearch()
{
    m_catalogue.cancelLiveSearch();
}

void CatalogueAdapter::vote(const ui::model::Station& station)
{
    if (convert::libraryIdOf(station.id) == 0) {
        m_votes.insert(station.id, station.name);
        m_catalogue.vote(station.id);
    }
}

void CatalogueAdapter::hide(const ui::model::Station& station)
{
    if (convert::libraryIdOf(station.id) == 0) {
        m_catalogue.hideStation(station.id, station.name);
    }
}

} // namespace radiobox::app
