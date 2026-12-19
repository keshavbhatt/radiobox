#include "services/catalogue/catalogue_writer.h"

#include "core/db/connection.h"
#include "core/db/search_text.h"
#include "services/catalogue/catalogue_schema.h"
#include "services/catalogue/dedupe.h"
#include "services/catalogue/logging.h"

#include <QElapsedTimer>
#include <QFile>
#include <QSqlQuery>
#include <QVariant>

#include <array>

using namespace Qt::StringLiterals;

namespace radiobox::services::catalogue {

namespace {

using core::db::Connection;
using core::db::Transaction;

constexpr qint64 kSecondsPerDay = 86400;

// Every column a live answer may change; the local ones (id, grouping) stay, and so do the
// counts the list is ranked by (votes, clicks, popularity). The directory's servers disagree on
// those (a station with 7,800 votes on one had none on another), so a live answer taken from
// whichever server replied moved stations up and down the list a moment after it was shown, and
// back at the next start. They change with the daily list, from one server at a time.
constexpr QStringView kUpsert =
    u"ON CONFLICT(uuid) DO UPDATE SET name = excluded.name, url = excluded.url, "
    u"url_resolved = excluded.url_resolved, homepage = excluded.homepage, favicon = excluded.favicon, "
    u"tags = excluded.tags, country = excluded.country, countrycode = excluded.countrycode, "
    u"state = excluded.state, language = excluded.language, languagecodes = excluded.languagecodes, "
    u"codec = excluded.codec, bitrate = excluded.bitrate, hls = excluded.hls, lastchange = excluded.lastchange, "
    u"geo_lat = excluded.geo_lat, geo_long = excluded.geo_long, name_key = excluded.name_key, "
    u"url_key = excluded.url_key, search_key = excluded.search_key";

qint64 dayOf(const QDateTime& when)
{
    return when.toSecsSinceEpoch() / kSecondsPerDay;
}

} // namespace

CatalogueWriter::CatalogueWriter(const Connection& connection)
    : m_connection(connection)
    , m_fullText(schema::hasFullText(connection))
{
    // A list half written when the app was killed or the power went: tens of megabytes of nothing.
    QFile::remove(stagePath());
}

bool CatalogueWriter::beginStage()
{
    endStage(); // left over from a run that stopped halfway
    m_staged = 0;
    return m_connection.execAll(schema::createStage(stagePath()));
}

bool CatalogueWriter::insertStation(QStringView table, const Station& station, QStringView conflict)
{
    QSqlQuery q = m_connection.query();
    q.prepare(schema::insertStatement(table, conflict));
    schema::bindStation(q, station, !m_fullText);
    if (!q.exec()) {
        Connection::logError(q);
        return false;
    }
    return true;
}

bool CatalogueWriter::insertLists(const Station& station, qint64 stationId)
{
    QSqlQuery q = m_connection.query();
    const std::array kinds{std::pair{schema::FacetKind::Tag, schema::splitList(station.tags)},
                           std::pair{schema::FacetKind::Language, schema::splitList(station.language)}};
    for (const auto& [kind, items] : kinds) {
        q.prepare(kind == schema::FacetKind::Tag
                      ? u"INSERT OR IGNORE INTO station_tags (station_id, tag) VALUES (?, ?)"_s
                      : u"INSERT OR IGNORE INTO station_languages (station_id, language) VALUES (?, ?)"_s);
        for (const QString& item : items) {
            q.addBindValue(stationId);
            q.addBindValue(item);
            if (!q.exec()) {
                Connection::logError(q);
                return false;
            }
        }
    }
    return true;
}

bool CatalogueWriter::stage(const StationList& batch)
{
    Transaction transaction(m_connection);
    QSqlQuery station = m_connection.query();
    QSqlQuery list = m_connection.query();
    if (!station.prepare(schema::insertStatement(u"stage")) ||
        !list.prepare(u"INSERT INTO stage_lists (uuid, kind, item) VALUES (?, ?, ?)"_s)) {
        Connection::logError(station);
        return false;
    }
    for (const Station& s : batch) {
        if (!s.isValid()) {
            continue;
        }
        schema::bindStation(station, s, !m_fullText);
        if (!station.exec()) {
            Connection::logError(station);
            return false;
        }
        const std::array kinds{std::pair{schema::FacetKind::Tag, schema::splitList(s.tags)},
                               std::pair{schema::FacetKind::Language, schema::splitList(s.language)}};
        for (const auto& [kind, items] : kinds) {
            for (const QString& item : items) {
                list.addBindValue(s.uuid);
                list.addBindValue(static_cast<int>(kind));
                list.addBindValue(item);
                if (!list.exec()) {
                    Connection::logError(list);
                    return false;
                }
            }
        }
        ++m_staged;
    }
    return transaction.commit();
}

bool CatalogueWriter::commitStage(const QString& source, const QDateTime& when)
{
    QElapsedTimer timer;
    timer.start();
    constexpr QStringView kListed =
        u"uuid, name, url, url_resolved, homepage, favicon, tags, country, "
        u"countrycode, state, language, languagecodes, codec, bitrate, hls, votes, "
        u"clickcount, clicktrend, lastchange, geo_lat, geo_long, name_key, url_key, "
        u"popularity, search_key";
    Transaction transaction(m_connection);
    QStringList statements;
    if (m_fullText) {
        statements << schema::dropFullTextTriggers();
    }
    statements
        << u"DELETE FROM station_tags"_s << u"DELETE FROM station_languages"_s << u"DELETE FROM stations"_s
        << u"INSERT OR REPLACE INTO stations (%1) SELECT %1 FROM stage ORDER BY popularity DESC"_s.arg(
               kListed)
        << u"INSERT OR IGNORE INTO station_tags (tag, station_id) SELECT l.item, s.id FROM stage_lists l "
           "JOIN stations s ON s.uuid = l.uuid WHERE l.kind = 2"_s
        << u"INSERT OR IGNORE INTO station_languages (language, station_id) SELECT l.item, s.id "
           "FROM stage_lists l JOIN stations s ON s.uuid = l.uuid WHERE l.kind = 1"_s;
    if (!transaction.isActive() || !m_connection.execAll(statements) || !groupAll() || !rebuildFacets()) {
        return false;
    }
    if (m_fullText &&
        !m_connection.execAll(QStringList{u"INSERT INTO stations_fts(stations_fts) VALUES ('rebuild')"_s}
                              << schema::createFullTextTriggers())) {
        return false;
    }
    if (!setMeta(schema::kMetaRefreshedAt, QString::number(when.toSecsSinceEpoch())) ||
        !setMeta(schema::kMetaSource, source) || !transaction.commit()) {
        return false;
    }
    endStage();
    // The replaced list went through the write-ahead log; give its room back.
    m_connection.exec(u"PRAGMA wal_checkpoint(TRUNCATE)"_s);
    qCInfo(lcCatalogue) << "the station list now has" << m_staged << "listings from the" << source << "in"
                        << timer.elapsed() << "ms";
    return true;
}

void CatalogueWriter::abortStage()
{
    endStage();
    m_staged = 0;
}

void CatalogueWriter::endStage()
{
    QSqlQuery attached = m_connection.query();
    if (attached.exec(u"SELECT 1 FROM pragma_database_list WHERE name = 'staging'"_s) && attached.next()) {
        attached.finish();
        m_connection.execAll(schema::dropStage());
    }
    QFile::remove(stagePath());
}

QString CatalogueWriter::stagePath() const
{
    const QString path = m_connection.path();
    return path == u":memory:"_s ? QString() : path + u".stage"_s;
}

bool CatalogueWriter::groupAll()
{
    QSqlQuery q = m_connection.query();
    if (!q.exec(u"SELECT id, name_key, countrycode, url_key, popularity FROM stations"_s)) {
        Connection::logError(q);
        return false;
    }
    std::vector<dedupe::Listing> listings;
    while (q.next()) {
        listings.push_back(dedupe::Listing{.id = q.value(0).toLongLong(),
                                           .nameKey = q.value(1).toString(),
                                           .countryCode = q.value(2).toString(),
                                           .streamKey = q.value(3).toString(),
                                           .popularity = q.value(4).toDouble()});
    }
    q.finish();
    if (!m_connection.exec(u"UPDATE stations SET group_id = id, is_primary = 1, other_streams = 0"_s)) {
        return false;
    }
    q.prepare(u"UPDATE stations SET group_id = ?, is_primary = ?, other_streams = ? WHERE id = ?"_s);
    for (const dedupe::Group& g : dedupe::groups(listings)) {
        q.addBindValue(g.groupId);
        q.addBindValue(g.primary ? 1 : 0);
        q.addBindValue(g.otherStreams);
        q.addBindValue(g.id);
        if (!q.exec()) {
            Connection::logError(q);
            return false;
        }
    }
    return true;
}

bool CatalogueWriter::groupOne(qint64 id, const Station& station, bool* primary)
{
    QSqlQuery q = m_connection.query();
    q.prepare(u"SELECT group_id FROM stations WHERE id <> ? AND name_key = ? AND name_key <> '' "
              "AND (countrycode = ? OR url_key = ?) ORDER BY is_primary DESC LIMIT 1"_s);
    q.addBindValue(id);
    q.addBindValue(core::db::text::key(station.name));
    q.addBindValue(station.countryCode.trimmed().toUpper());
    q.addBindValue(schema::streamKey(station.url));
    if (!q.exec()) {
        Connection::logError(q);
        return false;
    }
    const qint64 group = q.next() ? q.value(0).toLongLong() : id;
    q.finish();
    *primary = group == id;
    q.prepare(u"UPDATE stations SET group_id = ?, is_primary = ?, other_streams = 0 WHERE id = ?"_s);
    q.addBindValue(group);
    q.addBindValue(*primary ? 1 : 0);
    q.addBindValue(id);
    if (!q.exec()) {
        Connection::logError(q);
        return false;
    }
    if (*primary) {
        return true;
    }
    q.prepare(u"UPDATE stations SET other_streams = other_streams + 1 WHERE id = ?"_s);
    q.addBindValue(group);
    return q.exec();
}

bool CatalogueWriter::rebuildFacets()
{
    return m_connection.execAll({
        u"DELETE FROM facets"_s,
        u"INSERT INTO facets (kind, key, label, count) SELECT 0, countrycode, MAX(country), COUNT(*) "
        "FROM stations WHERE is_primary = 1 AND countrycode <> '' GROUP BY countrycode"_s,
        u"INSERT INTO facets (kind, key, label, count) SELECT 1, l.language, l.language, COUNT(*) "
        "FROM station_languages l JOIN stations s ON s.id = l.station_id WHERE s.is_primary = 1 "
        "GROUP BY l.language"_s,
        u"INSERT INTO facets (kind, key, label, count) SELECT 2, t.tag, t.tag, COUNT(*) "
        "FROM station_tags t JOIN stations s ON s.id = t.station_id WHERE s.is_primary = 1 GROUP BY t.tag"_s,
        u"INSERT INTO facets (kind, key, label, count) SELECT 3, codec, codec, COUNT(*) "
        "FROM stations WHERE is_primary = 1 AND codec <> '' GROUP BY codec"_s,
    });
}

CatalogueWriter::MergeResult CatalogueWriter::merge(const StationList& stations)
{
    MergeResult result;
    Transaction transaction(m_connection);
    QSqlQuery find = m_connection.query();
    find.prepare(u"SELECT id FROM stations WHERE uuid = ?"_s);
    auto idOf = [&find](const QString& uuid) -> qint64 {
        find.addBindValue(uuid);
        const qint64 id = find.exec() && find.next() ? find.value(0).toLongLong() : 0;
        find.finish();
        return id;
    };
    for (const Station& station : stations) {
        if (!station.isValid()) {
            continue;
        }
        const bool known = idOf(station.uuid) != 0;
        if (!insertStation(u"stations", station, kUpsert)) {
            result.ok = false;
            return result;
        }
        const qint64 id = idOf(station.uuid);
        bool primary = true;
        const bool listed =
            m_connection.exec(u"DELETE FROM station_tags WHERE station_id = %1"_s.arg(id)) &&
            m_connection.exec(u"DELETE FROM station_languages WHERE station_id = %1"_s.arg(id)) &&
            insertLists(station, id) && (known || groupOne(id, station, &primary));
        if (!listed) {
            result.ok = false;
            return result;
        }
        if (known) {
            ++result.updated;
        } else if (primary) {
            result.added.append(station.uuid);
        }
    }
    if (!result.added.isEmpty() && !rebuildFacets()) {
        result.ok = false;
        return result;
    }
    result.ok = transaction.commit();
    return result;
}

void CatalogueWriter::recordFailure(const QString& uuid, const QDateTime& when)
{
    QSqlQuery q = m_connection.query();
    q.prepare(u"INSERT INTO health (uuid, failures, fail_days, last_fail_day, last_fail_at) "
              "VALUES (:uuid, 1, 1, :day, :at) ON CONFLICT(uuid) DO UPDATE SET "
              "failures = CASE WHEN last_fail_at < :forget1 THEN 1 ELSE failures + 1 END, "
              "fail_days = CASE WHEN last_fail_at < :forget2 THEN 1 "
              "WHEN last_fail_day <> excluded.last_fail_day THEN fail_days + 1 ELSE fail_days END, "
              "last_fail_day = excluded.last_fail_day, last_fail_at = excluded.last_fail_at"_s);
    q.bindValue(u":uuid"_s, uuid);
    q.bindValue(u":day"_s, dayOf(when));
    q.bindValue(u":at"_s, when.toSecsSinceEpoch());
    const qint64 forget = when.toSecsSinceEpoch() - (kHealthMemoryDays * kSecondsPerDay);
    q.bindValue(u":forget1"_s, forget);
    q.bindValue(u":forget2"_s, forget);
    if (!q.exec()) {
        Connection::logError(q);
    }
}

void CatalogueWriter::recordSuccess(const QString& uuid)
{
    QSqlQuery q = m_connection.query();
    q.prepare(u"DELETE FROM health WHERE uuid = ?"_s);
    q.addBindValue(uuid);
    if (!q.exec()) {
        Connection::logError(q);
    }
}

bool CatalogueWriter::setHidden(const QString& uuid, const QString& name, bool hidden, const QDateTime& when)
{
    QSqlQuery q = m_connection.query();
    if (hidden) {
        q.prepare(u"INSERT OR REPLACE INTO hidden (uuid, name, hidden_at) VALUES (?, ?, ?)"_s);
        q.addBindValue(uuid);
        q.addBindValue(name);
        q.addBindValue(when.toSecsSinceEpoch());
    } else {
        q.prepare(u"DELETE FROM hidden WHERE uuid = ?"_s);
        q.addBindValue(uuid);
    }
    if (!q.exec()) {
        Connection::logError(q);
        return false;
    }
    return true;
}

bool CatalogueWriter::setMeta(QStringView key, const QString& value)
{
    QSqlQuery q = m_connection.query();
    q.prepare(u"INSERT OR REPLACE INTO meta (key, value) VALUES (?, ?)"_s);
    q.addBindValue(key.toString());
    q.addBindValue(value);
    if (!q.exec()) {
        Connection::logError(q);
        return false;
    }
    return true;
}

} // namespace radiobox::services::catalogue
