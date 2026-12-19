#pragma once

#include "services/catalogue/station.h"

#include <QSqlQuery>
#include <QString>
#include <QStringList>
#include <QStringView>

namespace radiobird::core::db {
class Connection;
}

/// The catalogue's SQLite schema and the row form of a Station, shared by the reader and the
/// writer.
namespace radiobird::services::catalogue::schema {

/// The newest schema version this build makes (PRAGMA user_version).
inline constexpr int kVersion = 1;

/// Opens the catalogue database at `path` on `connection` and brings its schema up to date.
/// Station rows are thrown away when the schema of the stations changes (they come back from
/// the bundled list or the next refresh); what the user did here (failed plays, hidden
/// stations) is kept.
bool open(core::db::Connection& connection, const QString& path);

/// Whether the database has the full-text index (SQLite built with FTS5). Without it search
/// falls back to a slower LIKE over a folded copy of the searchable text.
[[nodiscard]] bool hasFullText(const core::db::Connection& connection);
/// The triggers that keep the full-text index in step with single-row changes. A bulk replace
/// drops them, rebuilds the index once and makes them again.
[[nodiscard]] QStringList createFullTextTriggers();
[[nodiscard]] QStringList dropFullTextTriggers();
/// The staging tables a full list is written into before it replaces the stations in one
/// transaction, in a database file of their own (`stagePath`, attached as "staging") so the
/// catalogue's file does not grow by a second copy: `stage` has the stations' columns,
/// `stage_lists` (uuid, kind, item) their folded tags (kind 2) and languages (kind 1).
[[nodiscard]] QStringList createStage(const QString& stagePath);
[[nodiscard]] QStringList dropStage();

/// The station columns in the order readStation() expects, for "SELECT <columns> FROM stations s".
[[nodiscard]] QString selectColumns();
/// Reads a row selected with selectColumns(), starting at column `first`.
[[nodiscard]] Station readStation(const QSqlQuery& query, int first = 0);

/// The INSERT INTO <table> statement for a station with its derived columns, values bound by
/// bindStation().
[[nodiscard]] QString insertStatement(QStringView table, QStringView conflict = {});
/// Binds a station and the keys the store derives from it (folded name, stream key,
/// popularity, the folded search text when there is no full-text index).
void bindStation(QSqlQuery& query, const Station& station, bool withSearchText);

/// The key two listings of one stream share: scheme, "www.", a trailing slash and case dropped.
[[nodiscard]] QString streamKey(QStringView url);
/// How much a station is played and liked, as one number for sorting.
[[nodiscard]] double popularity(const Station& station);
/// The folded tags or languages of a comma (or semicolon) separated list, without repeats.
[[nodiscard]] QStringList splitList(QStringView list);

/// Facet kinds in the facets table.
enum class FacetKind
{
    Country = 0,
    Language = 1,
    Tag = 2,
    Codec = 3,
};

/// Meta keys.
inline constexpr QStringView kMetaRefreshedAt = u"refreshedAt"; ///< seconds since the epoch
inline constexpr QStringView kMetaSource = u"source";           ///< "seed" or "refresh"
inline constexpr QStringView kMetaSeedVersion = u"seedVersion"; ///< the fetch time of the seed

} // namespace radiobird::services::catalogue::schema
