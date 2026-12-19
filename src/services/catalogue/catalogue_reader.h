#pragma once

#include "services/catalogue/catalogue_schema.h"
#include "services/catalogue/station.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace radiobox::core::db {
class Connection;
}

namespace radiobox::services::catalogue {

enum class Sort
{
    Relevance, ///< best match for the typed words, then most played; Popular when nothing is typed
    Popular,
    Votes,
    Name,
    Bitrate,
    RecentlyChanged,
    Trending,
};

/// What a list of stations asks for. Every part is optional; empty means any.
struct StationQuery
{
    QString text;          ///< words, matched at word starts in name, tags, country, language
    QString countryCode;   ///< ISO 3166-1 alpha-2
    QString language;      ///< a key from facets(Language)
    QString tag;           ///< a key from facets(Tag)
    QStringList languages; ///< any of these keys from facets(Language): one language and its spellings
    QStringList tags;      ///< any of these keys from facets(Tag): one style and its spellings
    QString codec;         ///< a key from facets(Codec)
    QStringList codecs;    ///< any of these keys from facets(Codec): one format and its spellings
    int minBitrate = 0;
    Sort sort = Sort::Relevance;
    int limit = 50;
    int offset = 0;
    bool onePerStation = true; ///< duplicates merged (the "Show each station once" setting)
    bool hideDead = true;      ///< leave out stations that failed on several days lately
};

/// A way into the list with its number of stations: a country, a language, a style, a format.
struct Facet
{
    QString key;   ///< what a StationQuery takes
    QString label; ///< as listed (a country's name; tags and languages are folded words)
    int count = 0;
};

struct HiddenStation
{
    QString uuid;
    QString name;
    QDateTime hiddenAt;
};

/// Every read of the catalogue database, on one open connection (see schema::open). Fast enough
/// for the GUI thread: search is a full-text query with a limit.
class CatalogueReader
{
public:
    explicit CatalogueReader(const core::db::Connection& connection);

    [[nodiscard]] StationList search(const StationQuery& query) const;
    /// How many stations a query finds, without the limit.
    [[nodiscard]] int count(const StationQuery& query) const;

    /// Countries, languages, styles or formats, the largest first; limit < 0 for all.
    [[nodiscard]] QList<Facet> facets(schema::FacetKind kind, int limit = -1) const;
    /// The states, regions and cities the stations name, folded, each named by `least` stations or more.
    [[nodiscard]] QStringList stateNames(int least = 2) const;

    [[nodiscard]] std::optional<Station> station(const QString& uuid) const;
    /// The listed station at a stream address, the one shown first when several are.
    [[nodiscard]] std::optional<Station> stationAt(const QString& address) const;
    /// The stations of those that are known, in the order asked.
    [[nodiscard]] StationList stations(const QStringList& uuids) const;
    /// Every stream of the station `uuid` belongs to (itself included), the one shown first,
    /// then by bitrate.
    [[nodiscard]] StationList alternatives(const QString& uuid) const;

    /// Searches to offer when `text` finds nothing: the words spelled as listed stations spell
    /// them, or fewer words. Each suggestion finds something.
    [[nodiscard]] QStringList suggestions(const QString& text, int max = 3) const;

    /// Stations shown (duplicates merged).
    [[nodiscard]] int stationCount() const;
    [[nodiscard]] QString meta(QStringView key) const;
    [[nodiscard]] QList<HiddenStation> hidden() const;
    [[nodiscard]] bool hasFullText() const { return m_fullText; }

    /// The moment "lately" is measured from (tests set it; the clock otherwise).
    void setNow(const QDateTime& now) { m_now = now; }

private:
    struct Sql;
    [[nodiscard]] Sql build(const StationQuery& query, bool counting) const;
    /// The listed word nearest `word` (a typo or two away, the most used of equals, a swap of
    /// neighbours first); `word` itself when none is near. With `other`, never `word` itself:
    /// for a word that finds stations alone but not with the others ("bcc" for "bbc").
    [[nodiscard]] QString correctedWord(const QString& word, bool other = false) const;
    [[nodiscard]] QDateTime now() const;

    const core::db::Connection& m_connection;
    bool m_fullText = false;
    QDateTime m_now;
};

} // namespace radiobox::services::catalogue
