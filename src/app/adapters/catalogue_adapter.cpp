#include "app/adapters/catalogue_adapter.h"

#include "app/adapters/convert.h"
#include "services/catalogue/catalogue.h"

#include <QHash>
#include <QLocale>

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

CatalogueAdapter::~CatalogueAdapter() = default;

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
    return m_catalogue.isReady() ? m_catalogue.reader().count(toQuery({}, 0, 0)) : 0;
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

Stations CatalogueAdapter::listed(const cat::StationQuery& query) const
{
    Stations out;
    if (!m_catalogue.isReady()) {
        return out;
    }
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
    for (const ui::model::Choice& choice : choices(ChoiceKind::Style, count)) {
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
    return listed(toQuery(query, count, offset));
}

int CatalogueAdapter::searchCount(const ui::model::SearchQuery& query) const
{
    if (query.isEmpty() || !m_catalogue.isReady()) {
        return 0;
    }
    return m_catalogue.reader().count(toQuery(query, 0, 0));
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
    m_catalogue.searchLive(toQuery(query, cat::Catalogue::kLiveLimit, 0));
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
