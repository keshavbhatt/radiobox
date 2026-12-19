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

namespace radiobird::app {

namespace cat = services::catalogue;
using ui::model::ChoiceKind;
using ui::model::Stations;

namespace {

cat::schema::FacetKind facetOf(ChoiceKind kind)
{
    switch (kind) {
    case ChoiceKind::Country:
        return cat::schema::FacetKind::Country;
    case ChoiceKind::Language:
        return cat::schema::FacetKind::Language;
    case ChoiceKind::Style:
        return cat::schema::FacetKind::Tag;
    case ChoiceKind::Format:
        break;
    }
    return cat::schema::FacetKind::Codec;
}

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
    // The cleaned lists are made again from the new list before anyone asks for them.
    const auto forget = [this] { m_lists.reset(); };
    connect(&m_catalogue, &cat::Catalogue::ready, this, forget);
    connect(&m_catalogue, &cat::Catalogue::stationsChanged, this, forget);
    connect(&m_catalogue, &cat::Catalogue::hiddenChanged, this, forget);
    connect(&m_catalogue, &cat::Catalogue::ready, this, &CatalogueAdapter::changed);
    connect(&m_catalogue, &cat::Catalogue::stationsChanged, this, &CatalogueAdapter::changed);
    connect(&m_catalogue, &cat::Catalogue::hiddenChanged, this, &CatalogueAdapter::changed);
    connect(&m_catalogue, &cat::Catalogue::liveSearchStarted, this, &CatalogueAdapter::onlineSearchStarted);
    connect(&m_catalogue, &cat::Catalogue::liveSearchUnavailable, this, &CatalogueAdapter::onlineSearchUnavailable);
    connect(&m_catalogue, &cat::Catalogue::liveSearchFinished, this,
            [this](const QString& text, const QStringList& added) {
                Stations found;
                if (m_catalogue.isReady()) {
                    for (const cat::Station& s : m_catalogue.reader().stations(added)) {
                        ui::model::Station station = convert::toModel(s);
                        station.isNew = true;
                        found << station;
                    }
                }
                Q_EMIT onlineSearchFinished(text, found);
            });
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
            Qt::QueuedConnection);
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

quint64 CatalogueAdapter::requestSearch(const ui::model::SearchQuery& query, int offset, int count, bool withCount)
{
    const quint64 ticket = ++m_ticket;
    const bool empty = query.isEmpty();
    const cat::StationQuery asked = ruled(localQuery(query, count, offset));
    if (m_searchContext == nullptr || empty) {
        QMetaObject::invokeMethod(
            this,
            [this, ticket, asked, withCount, empty] {
                if (ticket <= m_dropBelow->load()) {
                    return;
                }
                const bool read = !empty && m_catalogue.isReady();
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
        Q_EMIT changed();
    }
}

int CatalogueAdapter::stationCount() const
{
    // What a search with no words and no filter can find: duplicates merged, hidden and
    // long-dead stations left out, as search itself does.
    return m_catalogue.isReady() ? m_catalogue.reader().count(ruled(toQuery({}, 0, 0))) : 0;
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
    }
    return q;
}

void CatalogueAdapter::setShownRules(bool hideDead, bool onePerStation)
{
    if (hideDead != m_hideDead || onePerStation != m_onePerStation) {
        m_hideDead = hideDead;
        m_onePerStation = onePerStation;
        Q_EMIT changed();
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
    const auto spellings = [](const QList<choice_lists::Group>& groups, const QHash<QString, qsizetype>& named,
                              const QString& asked) {
        const auto at = named.constFind(asked.toLower());
        return at == named.cend() ? QStringList{asked} : groups.at(*at).keys;
    };
    if (!q.tag.isEmpty()) {
        q.tags = spellings(lists().styles, lists().styleNamed, q.tag);
        q.tag.clear();
    }
    if (!q.language.isEmpty()) {
        q.languages = spellings(lists().languages, lists().languageNamed, q.language);
        q.language.clear();
    }
    return q;
}

const CatalogueAdapter::Lists& CatalogueAdapter::lists() const
{
    if (m_lists) {
        return *m_lists;
    }
    Lists made;
    if (m_catalogue.isReady()) {
        const cat::CatalogueReader& reader = m_catalogue.reader();
        const QList<cat::Facet> languages = reader.facets(cat::schema::FacetKind::Language, -1);
        const QSet<QString> places =
            choice_lists::placeNames(reader.facets(cat::schema::FacetKind::Country, -1), reader.stateNames());
        // A style needs some stations to be one; fewer in a small list, as a test's.
        const int least = std::clamp(stationCount() / choice_lists::kStationsPerLeast, 1,
                                     choice_lists::kLeastStationsForStyle);
        made.styles = choice_lists::styles(reader.facets(cat::schema::FacetKind::Tag, -1), languages, places, least);
        made.languages = choice_lists::languages(languages, places,
                                                 std::min(least, choice_lists::kLeastStationsForLanguage));
    }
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
    if (m_catalogue.isReady()) {
        m_lists = std::move(made);
        return *m_lists;
    }
    static const Lists none;
    return none;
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
    const QString code = country == homeCountry() ? m_homeCode : convert::countryCode(country);
    if (code.isEmpty()) {
        return {};
    }
    cat::StationQuery q;
    q.countryCode = code;
    q.sort = cat::Sort::Popular;
    q.limit = count;
    return listed(q);
}

Stations CatalogueAdapter::trending(int count) const
{
    cat::StationQuery q;
    q.sort = cat::Sort::Trending;
    q.limit = count;
    return listed(q);
}

Stations CatalogueAdapter::topVoted(int count) const
{
    cat::StationQuery q;
    q.sort = cat::Sort::Votes;
    q.limit = count;
    return listed(q);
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
    QList<ui::model::Choice> out;
    if (!m_catalogue.isReady()) {
        return out;
    }
    if (kind == ChoiceKind::Style || kind == ChoiceKind::Language) {
        const QList<choice_lists::Group>& groups = kind == ChoiceKind::Style ? lists().styles : lists().languages;
        for (const choice_lists::Group& group : groups) {
            if (count >= 0 && out.size() >= count) {
                break;
            }
            out << ui::model::Choice{.key = group.key, .label = group.label, .count = group.count};
        }
        return out;
    }
    // Formats listed two ways ("AAC", "AAC+") are one choice, under the key with more stations.
    QHash<QString, qsizetype> seen;
    for (const cat::Facet& facet : m_catalogue.reader().facets(facetOf(kind), -1)) {
        const QString label = labelOf(kind, facet);
        if (label.isEmpty()) {
            continue;
        }
        if (const auto at = seen.constFind(label); at != seen.cend()) {
            out[*at].count += facet.count;
            continue;
        }
        if (count >= 0 && out.size() >= count) {
            break;
        }
        seen.insert(label, out.size());
        out << ui::model::Choice{.key = facet.key, .label = label, .count = facet.count};
    }
    return out;
}

int CatalogueAdapter::choiceCount(ChoiceKind kind) const
{
    return static_cast<int>(choices(kind).size());
}

Stations CatalogueAdapter::search(const ui::model::SearchQuery& query, int count, int offset) const
{
    if (query.isEmpty()) {
        return {};
    }
    return listed(localQuery(query, count, offset));
}

int CatalogueAdapter::searchCount(const ui::model::SearchQuery& query) const
{
    if (query.isEmpty() || !m_catalogue.isReady()) {
        return 0;
    }
    return m_catalogue.reader().count(ruled(localQuery(query, 0, 0)));
}

QStringList CatalogueAdapter::suggestions(const QString& text) const
{
    return m_catalogue.isReady() ? m_catalogue.reader().suggestions(text) : QStringList();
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
        m_catalogue.vote(station.id);
    }
}

void CatalogueAdapter::hide(const ui::model::Station& station)
{
    if (convert::libraryIdOf(station.id) == 0) {
        m_catalogue.hideStation(station.id, station.name);
    }
}

} // namespace radiobird::app
