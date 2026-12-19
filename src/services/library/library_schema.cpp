#include "services/library/library_schema.h"

#include "core/db/connection.h"

#include <QTimeZone>
#include <QVariant>

using namespace Qt::StringLiterals;

namespace radiobird::services::library::schema {

namespace {

bool createVersion1(const core::db::Connection& c)
{
    return c.execAll({
        // A copy of every station the user keeps or played, with the user's changes.
        u"CREATE TABLE stations (id INTEGER PRIMARY KEY, uuid TEXT UNIQUE, name TEXT NOT NULL, "
        "url TEXT NOT NULL, homepage TEXT NOT NULL DEFAULT '', favicon TEXT NOT NULL DEFAULT '', "
        "tags TEXT NOT NULL DEFAULT '', country TEXT NOT NULL DEFAULT '', "
        "countrycode TEXT NOT NULL DEFAULT '', language TEXT NOT NULL DEFAULT '', "
        "codec TEXT NOT NULL DEFAULT '', bitrate INTEGER NOT NULL DEFAULT 0, "
        "picture TEXT NOT NULL DEFAULT '', own INTEGER NOT NULL DEFAULT 0, "
        "edited INTEGER NOT NULL DEFAULT 0, loudness INTEGER NOT NULL DEFAULT 0, "
        "added_at INTEGER NOT NULL, removed_at INTEGER)"_s,
        u"CREATE INDEX stations_url ON stations(url)"_s,
        u"CREATE TABLE folders (id INTEGER PRIMARY KEY, name TEXT NOT NULL, position INTEGER NOT NULL)"_s,
        u"CREATE TABLE favourites (station_id INTEGER PRIMARY KEY REFERENCES stations(id) ON DELETE CASCADE, "
        "folder_id INTEGER REFERENCES folders(id) ON DELETE SET NULL, position INTEGER NOT NULL, "
        "pinned INTEGER NOT NULL DEFAULT 0, added_at INTEGER NOT NULL, removed_at INTEGER)"_s,
        u"CREATE TABLE station_history (id INTEGER PRIMARY KEY, "
        "station_id INTEGER NOT NULL REFERENCES stations(id) ON DELETE CASCADE, started_at INTEGER NOT NULL, "
        "seconds INTEGER NOT NULL DEFAULT 0)"_s,
        u"CREATE INDEX station_history_started ON station_history(started_at)"_s,
        u"CREATE INDEX station_history_station ON station_history(station_id)"_s,
        u"CREATE TABLE song_history (id INTEGER PRIMARY KEY, "
        "station_id INTEGER REFERENCES stations(id) ON DELETE SET NULL, station_name TEXT NOT NULL, "
        "artist TEXT NOT NULL DEFAULT '', title TEXT NOT NULL, played_at INTEGER NOT NULL, "
        "search_key TEXT NOT NULL DEFAULT '')"_s,
        u"CREATE INDEX song_history_played ON song_history(played_at)"_s,
        u"CREATE TABLE meta (key TEXT PRIMARY KEY, value TEXT) WITHOUT ROWID"_s,
    });
}

QString text(const QSqlQuery& q, int column)
{
    return q.value(column).toString();
}

} // namespace

bool open(core::db::Connection& connection, const QString& path)
{
    return connection.open(path) && core::db::migrate(connection, {createVersion1});
}

QString selectColumns()
{
    return u"s.id, s.uuid, s.name, s.url, s.homepage, s.favicon, s.tags, s.country, "
           "s.countrycode, s.language, s.codec, s.bitrate, s.picture, s.own, s.edited, s.loudness, "
           "s.added_at, f.station_id IS NOT NULL, COALESCE(f.folder_id, 0), COALESCE(f.pinned, 0), "
           "COALESCE(f.position, 0)"_s;
}

LibraryStation readStation(const QSqlQuery& q, int first)
{
    int i = first;
    LibraryStation s;
    s.id = q.value(i++).toLongLong();
    s.uuid = text(q, i++);
    s.name = text(q, i++);
    s.url = text(q, i++);
    s.homepage = text(q, i++);
    s.favicon = text(q, i++);
    s.tags = text(q, i++);
    s.country = text(q, i++);
    s.countryCode = text(q, i++);
    s.language = text(q, i++);
    s.codec = text(q, i++);
    s.bitrate = q.value(i++).toInt();
    s.picture = text(q, i++);
    s.own = q.value(i++).toBool();
    s.edited = q.value(i++).toInt();
    s.loudness = q.value(i++).toInt();
    s.addedAt = QDateTime::fromSecsSinceEpoch(q.value(i++).toLongLong(), QTimeZone::UTC);
    s.favourite = q.value(i++).toBool();
    s.folderId = q.value(i++).toLongLong();
    s.pinned = q.value(i++).toBool();
    s.position = q.value(i).toInt();
    return s;
}

} // namespace radiobird::services::library::schema
