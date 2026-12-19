#include "services/catalogue/catalogue_schema.h"

#include "core/db/connection.h"
#include "core/db/search_text.h"
#include "services/catalogue/logging.h"

#include <QSqlRecord>
#include <QVariant>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace radiobox::services::catalogue::schema {

namespace text = core::db::text;

namespace {

// The station columns radio-browser gives, then the ones the store derives. The derived ones are
// written by bindStation() and the dedupe pass.
constexpr QStringView kListedColumns = u"uuid, name, url, url_resolved, homepage, favicon, tags, country, "
                                       u"countrycode, state, language, languagecodes, codec, bitrate, hls, "
                                       u"votes, clickcount, clicktrend, lastchange, geo_lat, geo_long";
constexpr QStringView kDerivedColumns = u"name_key, url_key, popularity, search_key";
constexpr int kListedCount = 21;
constexpr int kDerivedCount = 4;

QString stationTable(QStringView table, bool unique)
{
    return u"CREATE TABLE %1 ("
           "id INTEGER PRIMARY KEY, uuid TEXT NOT NULL%2, name TEXT NOT NULL, url TEXT NOT NULL, "
           "url_resolved TEXT NOT NULL DEFAULT '', homepage TEXT NOT NULL DEFAULT '', "
           "favicon TEXT NOT NULL DEFAULT '', tags TEXT NOT NULL DEFAULT '', "
           "country TEXT NOT NULL DEFAULT '', countrycode TEXT NOT NULL DEFAULT '', "
           "state TEXT NOT NULL DEFAULT '', language TEXT NOT NULL DEFAULT '', "
           "languagecodes TEXT NOT NULL DEFAULT '', codec TEXT NOT NULL DEFAULT '', "
           "bitrate INTEGER NOT NULL DEFAULT 0, hls INTEGER NOT NULL DEFAULT 0, "
           "votes INTEGER NOT NULL DEFAULT 0, clickcount INTEGER NOT NULL DEFAULT 0, "
           "clicktrend INTEGER NOT NULL DEFAULT 0, lastchange INTEGER NOT NULL DEFAULT 0, geo_lat REAL, "
           "geo_long REAL, name_key TEXT NOT NULL DEFAULT '', url_key TEXT NOT NULL DEFAULT '', "
           "popularity REAL NOT NULL DEFAULT 0, search_key TEXT, group_id INTEGER NOT NULL DEFAULT 0, "
           "is_primary INTEGER NOT NULL DEFAULT 1, other_streams INTEGER NOT NULL DEFAULT 0)"_s.arg(
               table, unique ? u" UNIQUE"_s : QString());
}

bool createVersion1(const core::db::Connection& c)
{
    QStringList statements{
        stationTable(u"stations", true),
        u"CREATE INDEX stations_popular ON stations(is_primary, popularity DESC)"_s,
        u"CREATE INDEX stations_country ON stations(countrycode, popularity DESC)"_s,
        u"CREATE INDEX stations_group ON stations(group_id)"_s,
        u"CREATE INDEX stations_name_key ON stations(name_key)"_s,
        u"CREATE TABLE station_tags (tag TEXT NOT NULL, station_id INTEGER NOT NULL, "
        "PRIMARY KEY (tag, station_id)) WITHOUT ROWID"_s,
        u"CREATE INDEX station_tags_station ON station_tags(station_id)"_s,
        u"CREATE TABLE station_languages (language TEXT NOT NULL, station_id INTEGER NOT NULL, "
        "PRIMARY KEY (language, station_id)) WITHOUT ROWID"_s,
        u"CREATE INDEX station_languages_station ON station_languages(station_id)"_s,
        u"CREATE TABLE facets (kind INTEGER NOT NULL, key TEXT NOT NULL, label TEXT NOT NULL, "
        "count INTEGER NOT NULL, PRIMARY KEY (kind, key)) WITHOUT ROWID"_s,
        // What happened here, kept across refreshes: failed plays and stations the user hid.
        u"CREATE TABLE health (uuid TEXT PRIMARY KEY, failures INTEGER NOT NULL, fail_days INTEGER NOT NULL, "
        "last_fail_day INTEGER NOT NULL, last_fail_at INTEGER NOT NULL) WITHOUT ROWID"_s,
        u"CREATE TABLE hidden (uuid TEXT PRIMARY KEY, name TEXT NOT NULL, hidden_at INTEGER NOT NULL) "
        "WITHOUT ROWID"_s,
        u"CREATE TABLE meta (key TEXT PRIMARY KEY, value TEXT) WITHOUT ROWID"_s,
    };
    // RADIOBOX_CATALOGUE_NO_FTS makes the database the fallback way, to test it where FTS5 exists.
    if (c.hasFts5() && !qEnvironmentVariableIsSet("RADIOBOX_CATALOGUE_NO_FTS")) {
        statements << u"CREATE VIRTUAL TABLE stations_fts USING fts5(name, tags, country, language, "
                      "content='stations', content_rowid='id', tokenize='unicode61 remove_diacritics 2', "
                      "prefix='1 2 3')"_s
                   << u"CREATE VIRTUAL TABLE stations_vocab USING fts5vocab(stations_fts, 'row')"_s;
        statements << createFullTextTriggers();
    } else {
        qCWarning(lcCatalogue) << "this SQLite has no FTS5: search uses the slower fallback";
    }
    return c.execAll(statements);
}

// A station found by its address (Add a station, the dedupe pass), without a pass over the list.
bool createVersion2(const core::db::Connection& c)
{
    return c.execAll({u"CREATE INDEX IF NOT EXISTS stations_url_key ON stations(url_key)"_s});
}

QString value(const QSqlQuery& q, int column)
{
    return q.value(column).toString();
}

} // namespace

bool open(core::db::Connection& connection, const QString& path)
{
    if (!connection.open(path)) {
        return false;
    }
    return core::db::migrate(connection, {createVersion1, createVersion2});
}

bool hasFullText(const core::db::Connection& connection)
{
    QSqlQuery q = connection.query();
    return q.exec(u"SELECT 1 FROM sqlite_master WHERE name = 'stations_fts'"_s) && q.next();
}

QStringList createFullTextTriggers()
{
    const QString del = u"INSERT INTO stations_fts(stations_fts, rowid, name, tags, country, language) "
                        "VALUES ('delete', old.id, old.name, old.tags, old.country, old.language);"_s;
    const QString ins = u"INSERT INTO stations_fts(rowid, name, tags, country, language) "
                        "VALUES (new.id, new.name, new.tags, new.country, new.language);"_s;
    return {
        u"CREATE TRIGGER stations_fts_insert AFTER INSERT ON stations BEGIN "_s + ins + u" END"_s,
        u"CREATE TRIGGER stations_fts_delete AFTER DELETE ON stations BEGIN "_s + del + u" END"_s,
        u"CREATE TRIGGER stations_fts_update AFTER UPDATE OF name, tags, country, language ON stations "
        "BEGIN "_s +
            del + u' ' + ins + u" END"_s,
    };
}

QStringList createStage(const QString& stagePath)
{
    QString quoted = stagePath;
    quoted.replace(u'\'', u"''"_s);
    return {
        u"ATTACH DATABASE '%1' AS staging"_s.arg(quoted),
        u"PRAGMA staging.journal_mode = OFF"_s,
        u"PRAGMA staging.synchronous = OFF"_s,
        u"DROP TABLE IF EXISTS staging.stage"_s,
        u"DROP TABLE IF EXISTS staging.stage_lists"_s,
        stationTable(u"staging.stage", false),
        u"CREATE TABLE staging.stage_lists (uuid TEXT NOT NULL, kind INTEGER NOT NULL, item TEXT NOT NULL)"_s,
    };
}

QStringList dropStage()
{
    return {u"DETACH DATABASE staging"_s};
}

QStringList dropFullTextTriggers()
{
    return {u"DROP TRIGGER IF EXISTS stations_fts_insert"_s, u"DROP TRIGGER IF EXISTS stations_fts_delete"_s,
            u"DROP TRIGGER IF EXISTS stations_fts_update"_s};
}

QString selectColumns()
{
    return u"s.id, s.uuid, s.name, s.url, s.url_resolved, s.homepage, s.favicon, s.tags, s.country, "
           "s.countrycode, s.state, s.language, s.languagecodes, s.codec, s.bitrate, s.hls, s.votes, "
           "s.clickcount, s.clicktrend, s.lastchange, s.geo_lat, s.geo_long, s.other_streams"_s;
}

Station readStation(const QSqlQuery& q, int first)
{
    int i = first + 1; // the id is not part of a Station
    Station s;
    s.uuid = value(q, i++);
    s.name = value(q, i++);
    s.url = value(q, i++);
    s.urlResolved = value(q, i++);
    s.homepage = value(q, i++);
    s.favicon = value(q, i++);
    s.tags = value(q, i++);
    s.country = value(q, i++);
    s.countryCode = value(q, i++);
    s.state = value(q, i++);
    s.language = value(q, i++);
    s.languageCodes = value(q, i++);
    s.codec = value(q, i++);
    s.bitrate = q.value(i++).toInt();
    s.hls = q.value(i++).toBool();
    s.votes = q.value(i++).toInt();
    s.clickCount = q.value(i++).toInt();
    s.clickTrend = q.value(i++).toInt();
    s.lastChange = q.value(i++).toLongLong();
    const QVariant lat = q.value(i++);
    const QVariant lon = q.value(i++);
    s.hasGeo = !lat.isNull() && !lon.isNull();
    s.geoLat = lat.toDouble();
    s.geoLong = lon.toDouble();
    s.otherStreams = q.value(i).toInt();
    return s;
}

QString insertStatement(QStringView table, QStringView conflict)
{
    // Qt binds an empty QString as NULL; the text columns take '' instead.
    constexpr int kLastText = 12;
    constexpr int kNameKey = kListedCount;
    constexpr int kUrlKey = kListedCount + 1;
    QStringList marks;
    for (int i = 0; i < kListedCount + kDerivedCount; ++i) {
        marks << (i <= kLastText || i == kNameKey || i == kUrlKey ? u"COALESCE(?, '')"_s : u"?"_s);
    }
    return u"INSERT INTO %1 (%2, %3) VALUES (%4) %5"_s.arg(table, kListedColumns, kDerivedColumns,
                                                           marks.join(u", "), conflict);
}

void bindStation(QSqlQuery& q, const Station& s, bool withSearchText)
{
    const QString nameKey = text::key(s.name);
    q.addBindValue(s.uuid);
    q.addBindValue(s.name.trimmed());
    q.addBindValue(s.url.trimmed());
    q.addBindValue(s.urlResolved.trimmed());
    q.addBindValue(s.homepage.trimmed());
    q.addBindValue(s.favicon.trimmed());
    q.addBindValue(s.tags.trimmed());
    q.addBindValue(s.country.trimmed());
    q.addBindValue(s.countryCode.trimmed().toUpper());
    q.addBindValue(s.state.trimmed());
    q.addBindValue(s.language.trimmed());
    q.addBindValue(s.languageCodes.trimmed());
    q.addBindValue(s.codec.trimmed().toUpper());
    q.addBindValue(s.bitrate);
    q.addBindValue(s.hls ? 1 : 0);
    q.addBindValue(s.votes);
    q.addBindValue(s.clickCount);
    q.addBindValue(s.clickTrend);
    q.addBindValue(s.lastChange);
    q.addBindValue(s.hasGeo ? QVariant(s.geoLat) : QVariant(QMetaType::fromType<double>()));
    q.addBindValue(s.hasGeo ? QVariant(s.geoLong) : QVariant(QMetaType::fromType<double>()));
    q.addBindValue(nameKey);
    q.addBindValue(streamKey(s.url));
    q.addBindValue(popularity(s));
    if (withSearchText) {
        q.addBindValue(QString(
            u' ' + text::key(QString(s.name + u' ' + s.tags + u' ' + s.country + u' ' + s.language))));
    } else {
        q.addBindValue(QVariant(QMetaType::fromType<QString>()));
    }
}

QString streamKey(QStringView url)
{
    QString key = url.trimmed().toString().toLower();
    if (const qsizetype scheme = key.indexOf(u"://"); scheme >= 0) {
        key.remove(0, scheme + 3);
    }
    if (key.startsWith(u"www.")) {
        key.remove(0, 4);
    }
    while (key.endsWith(u'/')) {
        key.chop(1);
    }
    return key;
}

double popularity(const Station& station)
{
    return std::log1p(std::max(0, station.clickCount)) + (0.5 * std::log1p(std::max(0, station.votes)));
}

QStringList splitList(QStringView list)
{
    QStringList result;
    for (const QStringView part : list.tokenize(u',')) {
        for (const QStringView piece : part.tokenize(u';')) {
            const QString k = text::key(piece);
            if (!k.isEmpty() && !result.contains(k)) {
                result.append(k);
            }
        }
    }
    return result;
}

} // namespace radiobox::services::catalogue::schema
