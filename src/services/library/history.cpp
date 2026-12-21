#include "services/library/history.h"

#include "core/db/connection.h"
#include "core/db/gui_guard.h"
#include "core/db/search_text.h"
#include "services/library/library_schema.h"

#include <QStringList>
#include <QTimeZone>
#include <QVariant>

using namespace Qt::StringLiterals;

namespace radiobox::services::library {

using core::db::Connection;
namespace text = core::db::text;

namespace {

bool run(QSqlQuery& q)
{
    if (!q.exec()) {
        Connection::logError(q);
        return false;
    }
    return true;
}

QDateTime fromSeconds(qint64 seconds)
{
    return QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC);
}

/// Only one station's songs, when `stationId` names one: the condition, bound by bindStation().
QString stationMatch(qint64 stationId)
{
    return stationId != 0 ? u"station_id = ?"_s : u"1"_s;
}

void bindStation(QSqlQuery& q, qint64 stationId)
{
    if (stationId != 0) {
        q.addBindValue(stationId);
    }
}

// "word1 word2" -> "key LIKE ? AND key LIKE ?" with "%word1%", "%word2%".
QString wordsMatch(QStringView column, const QString& search, QVariantList& values)
{
    QStringList parts;
    for (QString w : text::words(search)) {
        w.replace(u'\\', u"\\\\"_s).replace(u'%', u"\\%"_s).replace(u'_', u"\\_"_s);
        parts << u"%1 LIKE ? ESCAPE '\\'"_s.arg(column);
        values << QString(u'%' + w + u'%');
    }
    return parts.isEmpty() ? u"1"_s : parts.join(u" AND ");
}

} // namespace

History::History(const Connection& connection, QObject* parent)
    : QObject(parent)
    , m_connection(connection)
{}

qint64 History::startedPlaying(qint64 stationId, const QDateTime& when)
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection.query();
    q.prepare(u"INSERT INTO station_history (station_id, started_at) VALUES (?, ?)"_s);
    q.addBindValue(stationId);
    q.addBindValue(when.toSecsSinceEpoch());
    if (!run(q)) {
        return 0;
    }
    RADIOBOX_DB_DONE();
    Q_EMIT stationsChanged();
    return q.lastInsertId().toLongLong();
}

void History::stoppedPlaying(qint64 entry, const QDateTime& when)
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection.query();
    q.prepare(u"UPDATE station_history SET seconds = MAX(0, ? - started_at) WHERE id = ?"_s);
    q.addBindValue(when.toSecsSinceEpoch());
    q.addBindValue(entry);
    if (run(q)) {
        RADIOBOX_DB_DONE();
        Q_EMIT stationsChanged();
    }
}

QList<StationPlay> History::stations(const QString& search, const QDateTime& since, int limit, int offset) const
{
    RADIOBOX_DB_GUARD();
    QVariantList values;
    const QString match = wordsMatch(u"(' ' || s.name || ' ' || s.country || ' ' || s.tags)", search, values);
    QSqlQuery q = m_connection.query();
    q.prepare(
        u"SELECT h.id, h.started_at, h.seconds, %1 FROM station_history h JOIN stations s ON s.id = "
        u"h.station_id "
        "LEFT JOIN favourites f ON f.station_id = s.id AND f.removed_at IS NULL "
        "WHERE h.started_at >= ? AND s.removed_at IS NULL AND %2 ORDER BY h.started_at DESC, h.id DESC "
        "LIMIT ? OFFSET ?"_s.arg(schema::selectColumns(), match));
    q.addBindValue(since.isValid() ? since.toSecsSinceEpoch() : 0);
    for (const QVariant& v : values) {
        q.addBindValue(v);
    }
    q.addBindValue(limit);
    q.addBindValue(offset);
    QList<StationPlay> result;
    if (!run(q)) {
        return result;
    }
    while (q.next()) {
        result.append(StationPlay{.id = q.value(0).toLongLong(),
                                  .station = schema::readStation(q, 3),
                                  .startedAt = fromSeconds(q.value(1).toLongLong()),
                                  .seconds = q.value(2).toInt()});
    }
    return result;
}

QList<qint64> History::stationTimes(const QString& search, const QDateTime& since) const
{
    RADIOBOX_DB_GUARD();
    QVariantList values;
    const QString match = wordsMatch(u"(' ' || s.name || ' ' || s.country || ' ' || s.tags)", search, values);
    QSqlQuery q = m_connection.query();
    q.prepare(u"SELECT h.started_at FROM station_history h JOIN stations s ON s.id = h.station_id "
              "WHERE h.started_at >= ? AND s.removed_at IS NULL AND %1 ORDER BY h.started_at DESC, h.id DESC"_s.arg(
                  match));
    q.addBindValue(since.isValid() ? since.toSecsSinceEpoch() : 0);
    for (const QVariant& v : values) {
        q.addBindValue(v);
    }
    QList<qint64> result;
    if (!run(q)) {
        return result;
    }
    while (q.next()) {
        result.append(q.value(0).toLongLong());
    }
    return result;
}

int History::stationCount(const QDateTime& since) const
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection.query();
    q.prepare(u"SELECT COUNT(DISTINCT h.station_id) FROM station_history h JOIN stations s ON s.id = h.station_id "
              "WHERE h.started_at >= ? AND s.removed_at IS NULL"_s);
    q.addBindValue(since.isValid() ? since.toSecsSinceEpoch() : 0);
    return run(q) && q.next() ? q.value(0).toInt() : 0;
}

QList<LibraryStation> History::recentStations(int limit) const
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection.query();
    q.prepare(
        u"SELECT %1 FROM stations s LEFT JOIN favourites f ON f.station_id = s.id AND f.removed_at IS NULL "
        "JOIN (SELECT station_id, MAX(started_at) AS last FROM station_history GROUP BY station_id) h "
        "ON h.station_id = s.id WHERE s.removed_at IS NULL ORDER BY h.last DESC LIMIT ?"_s.arg(
            schema::selectColumns()));
    q.addBindValue(limit);
    QList<LibraryStation> result;
    if (!run(q)) {
        return result;
    }
    while (q.next()) {
        result.append(schema::readStation(q));
    }
    return result;
}

bool History::clearStations()
{
    RADIOBOX_DB_GUARD();
    if (!m_connection.exec(u"DELETE FROM station_history"_s)) {
        return false;
    }
    RADIOBOX_DB_DONE();
    Q_EMIT stationsChanged();
    return true;
}

qint64 History::addSong(qint64 stationId, const QString& stationName, const QString& artist,
                        const QString& title, const QDateTime& when)
{
    RADIOBOX_DB_GUARD();
    if (title.trimmed().isEmpty()) {
        return 0;
    }
    QSqlQuery last = m_connection.query();
    // Only a song named within the last minutes can be the same play: the time's index finds it.
    last.prepare(u"SELECT id, artist, title, played_at FROM song_history WHERE played_at >= ? AND station_name = ? "
                 "ORDER BY played_at DESC, id DESC LIMIT 1"_s);
    last.addBindValue(when.toSecsSinceEpoch() - (qint64{kSameSongMinutes} * 60));
    last.addBindValue(stationName);
    if (run(last) && last.next() && last.value(1).toString() == artist.trimmed() &&
        last.value(2).toString() == title.trimmed() &&
        when.toSecsSinceEpoch() - last.value(3).toLongLong() < qint64{kSameSongMinutes} * 60) {
        return last.value(0).toLongLong();
    }
    QSqlQuery q = m_connection.query();
    q.prepare(u"INSERT INTO song_history (station_id, station_name, artist, title, played_at, search_key) "
              "VALUES (?, COALESCE(?, ''), COALESCE(?, ''), ?, ?, ?)"_s);
    q.addBindValue(stationId > 0 ? QVariant(stationId) : QVariant(QMetaType::fromType<qint64>()));
    q.addBindValue(stationName);
    q.addBindValue(artist.trimmed());
    q.addBindValue(title.trimmed());
    q.addBindValue(when.toSecsSinceEpoch());
    q.addBindValue(QString(u' ' + text::key(QString(artist + u' ' + title + u' ' + stationName)) + u' '));
    if (!run(q)) {
        return 0;
    }
    RADIOBOX_DB_DONE();
    Q_EMIT songsChanged();
    return q.lastInsertId().toLongLong();
}

QList<SongPlay> History::songs(const QString& search, const QDateTime& since, int limit, int offset,
                               qint64 stationId) const
{
    RADIOBOX_DB_GUARD();
    QVariantList values;
    const QString match = wordsMatch(u"search_key", search, values);
    QSqlQuery q = m_connection.query();
    q.prepare(u"SELECT id, COALESCE(station_id, 0), station_name, artist, title, played_at FROM song_history "
              "WHERE played_at >= ? AND %1 AND %2 ORDER BY played_at DESC, id DESC LIMIT ? OFFSET ?"_s.arg(
                  match, stationMatch(stationId)));
    q.addBindValue(since.isValid() ? since.toSecsSinceEpoch() : 0);
    for (const QVariant& v : values) {
        q.addBindValue(v);
    }
    bindStation(q, stationId);
    q.addBindValue(limit);
    q.addBindValue(offset);
    QList<SongPlay> result;
    if (!run(q)) {
        return result;
    }
    while (q.next()) {
        result.append(SongPlay{.id = q.value(0).toLongLong(),
                               .stationId = q.value(1).toLongLong(),
                               .stationName = q.value(2).toString(),
                               .artist = q.value(3).toString(),
                               .title = q.value(4).toString(),
                               .playedAt = fromSeconds(q.value(5).toLongLong())});
    }
    return result;
}

QList<qint64> History::songTimes(const QString& search, const QDateTime& since, qint64 stationId) const
{
    RADIOBOX_DB_GUARD();
    QVariantList values;
    const QString match = wordsMatch(u"search_key", search, values);
    QSqlQuery q = m_connection.query();
    q.prepare(u"SELECT played_at FROM song_history WHERE played_at >= ? AND %1 AND %2 "
              "ORDER BY played_at DESC, id DESC"_s.arg(match, stationMatch(stationId)));
    q.addBindValue(since.isValid() ? since.toSecsSinceEpoch() : 0);
    for (const QVariant& v : values) {
        q.addBindValue(v);
    }
    bindStation(q, stationId);
    QList<qint64> result;
    if (!run(q)) {
        return result;
    }
    while (q.next()) {
        result.append(q.value(0).toLongLong());
    }
    return result;
}

int History::songCount(const QString& search, const QDateTime& since, qint64 stationId) const
{
    RADIOBOX_DB_GUARD();
    QVariantList values;
    const QString match = wordsMatch(u"search_key", search, values);
    QSqlQuery q = m_connection.query();
    q.prepare(u"SELECT COUNT(*) FROM song_history WHERE played_at >= ? AND %1 AND %2"_s.arg(match,
                                                                                         stationMatch(stationId)));
    q.addBindValue(since.isValid() ? since.toSecsSinceEpoch() : 0);
    for (const QVariant& v : values) {
        q.addBindValue(v);
    }
    bindStation(q, stationId);
    return run(q) && q.next() ? q.value(0).toInt() : 0;
}

bool History::clearSongs()
{
    RADIOBOX_DB_GUARD();
    if (!m_connection.exec(u"DELETE FROM song_history"_s)) {
        return false;
    }
    RADIOBOX_DB_DONE();
    Q_EMIT songsChanged();
    return true;
}

int History::forgetSongsBefore(const QDateTime& before)
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection.query();
    q.prepare(u"DELETE FROM song_history WHERE played_at < ?"_s);
    q.addBindValue(before.toSecsSinceEpoch());
    if (!run(q)) {
        return 0;
    }
    const int removed = q.numRowsAffected();
    if (removed > 0) {
        RADIOBOX_DB_DONE();
        Q_EMIT songsChanged();
    }
    return removed;
}

QList<SongPlay> History::allSongs() const
{
    RADIOBOX_DB_GUARD();
    return songs({}, {}, -1, 0);
}

} // namespace radiobox::services::library
