#include "services/library/library.h"

#include "core/app_paths.h"
#include "core/db/checkpointer.h"
#include "core/db/connection.h"
#include "core/db/gui_guard.h"
#include "services/library/history.h"
#include "services/library/library_schema.h"
#include "services/library/logging.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QVariant>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace radiobox::services::library {

using core::db::Connection;
using core::db::Transaction;

namespace {

qint64 nowSeconds()
{
    return QDateTime::currentSecsSinceEpoch();
}

bool run(QSqlQuery& q)
{
    if (!q.exec()) {
        Connection::logError(q);
        return false;
    }
    return true;
}

} // namespace

Library::Library(QObject* parent)
    : QObject(parent)
{}

Library::~Library()
{
    close();
}

bool Library::open(const QString& path)
{
    RADIOBOX_DB_GUARD();
    close();
    m_problem = {};
    const QString file = path.isEmpty() ? QDir(core::paths::dataDir()).filePath(u"library.sqlite"_s) : path;
    QDir().mkpath(QFileInfo(file).absolutePath());
    if (openFile(file)) {
        return true;
    }
    using core::db::Trouble;
    m_problem.file = file;
    m_problem.trouble = core::db::diagnose(file, kSchemaVersion);
    if (m_problem.trouble == Trouble::None) {
        m_problem.trouble = Trouble::Damaged;
    }
    qCWarning(lcLibrary) << "the library cannot be opened at" << file << "trouble"
                         << static_cast<int>(m_problem.trouble);
    if (m_problem.trouble == Trouble::Damaged) {
        // Nothing of it is deleted: it stays beside the new one.
        m_problem.keptAs = core::db::setAside(file, u"damaged");
        if (!m_problem.keptAs.isEmpty() && openFile(file)) {
            return true;
        }
        if (m_problem.keptAs.isEmpty()) {
            m_problem.trouble = Trouble::Unwritable;
        }
    }
    m_standIn = std::make_unique<QTemporaryDir>();
    if (!m_standIn->isValid()) {
        m_standIn.reset();
        return false;
    }
    const QString standIn = m_standIn->filePath(u"library.sqlite"_s);
    // A file that can be read but not written (or is held by another program) is shown as it
    // is: a copy of it stands in.
    if (m_problem.trouble == Trouble::Unwritable || m_problem.trouble == Trouble::Busy) {
        if (QFile::copy(file, standIn)) {
            QFile::copy(file + u"-wal"_s, standIn + u"-wal"_s);
            QFile::setPermissions(standIn, QFile::ReadOwner | QFile::WriteOwner);
            QFile::setPermissions(standIn + u"-wal"_s, QFile::ReadOwner | QFile::WriteOwner);
        }
        if (openFile(standIn)) {
            qCWarning(lcLibrary) << "this session works on a copy at" << standIn;
            return true;
        }
        QFile::remove(standIn);
        QFile::remove(standIn + u"-wal"_s);
        QFile::remove(standIn + u"-shm"_s);
    }
    if (openFile(standIn)) {
        qCWarning(lcLibrary) << "this session keeps its changes in a stand-in at" << standIn;
        return true;
    }
    m_standIn.reset();
    return false;
}

bool Library::openFile(const QString& file)
{
    m_history.reset();
    m_connection = std::make_unique<Connection>();
    if (!schema::open(*m_connection, file) || !writable()) {
        m_connection.reset();
        return false;
    }
    m_history = std::make_unique<History>(*m_connection);
    // Favourites and history are written on the window's thread: their checkpoints are not.
    m_checkpointer = std::make_unique<core::db::Checkpointer>();
    m_checkpointer->start(*m_connection);
    // What was removed in an earlier session can no longer be undone.
    tidy();
    return true;
}

bool Library::writable() const
{
    // Another program holding the file locked would make every change wait and then fail.
    m_connection->exec(u"PRAGMA busy_timeout = 300"_s);
    const bool ok = m_connection->exec(u"BEGIN IMMEDIATE"_s) && m_connection->exec(u"ROLLBACK"_s);
    m_connection->exec(u"PRAGMA busy_timeout = 5000"_s);
    return ok;
}

bool Library::openToRead(const QString& path)
{
    close();
    m_connection = std::make_unique<Connection>();
    if (!schema::open(*m_connection, path)) {
        qCWarning(lcLibrary) << "the library cannot be read at" << path;
        m_connection.reset();
        return false;
    }
    m_history = std::make_unique<History>(*m_connection);
    return true;
}

void Library::close()
{
    m_checkpointer.reset();
    m_history.reset();
    m_connection.reset();
    m_standIn.reset();
}

bool Library::isOpen() const
{
    return m_connection != nullptr;
}

QList<LibraryStation> Library::selectStations(const QString& where, const QVariantList& values) const
{
    QSqlQuery q = m_connection->query();
    q.prepare(
        u"SELECT %1 FROM stations s LEFT JOIN favourites f ON f.station_id = s.id AND f.removed_at IS NULL "
        "WHERE %2"_s.arg(schema::selectColumns(), where));
    for (const QVariant& v : values) {
        q.addBindValue(v);
    }
    QList<LibraryStation> result;
    if (!run(q)) {
        return result;
    }
    while (q.next()) {
        result.append(schema::readStation(q));
    }
    return result;
}

std::optional<LibraryStation> Library::station(qint64 id) const
{
    RADIOBOX_DB_GUARD();
    const auto found = selectStations(u"s.id = ? AND s.removed_at IS NULL"_s, {id});
    return found.isEmpty() ? std::nullopt : std::optional(found.first());
}

std::optional<LibraryStation> Library::stationByUuid(const QString& uuid) const
{
    RADIOBOX_DB_GUARD();
    if (uuid.isEmpty()) {
        return std::nullopt;
    }
    const auto found = selectStations(u"s.uuid = ? AND s.removed_at IS NULL"_s, {uuid});
    return found.isEmpty() ? std::nullopt : std::optional(found.first());
}

qint64 Library::remember(const catalogue::Station& s)
{
    RADIOBOX_DB_GUARD();
    const LibraryStation copy = LibraryStation::fromCatalogue(s);
    QSqlQuery q = m_connection->query();
    // The user's own changes (edited flags) win over the directory's.
    q.prepare(
        u"INSERT INTO stations (uuid, name, url, homepage, favicon, tags, country, countrycode, language, "
        "codec, bitrate, added_at) VALUES (:uuid, COALESCE(:name, ''), COALESCE(:url, ''), "
        "COALESCE(:homepage, ''), COALESCE(:favicon, ''), COALESCE(:tags, ''), COALESCE(:country, ''), "
        "COALESCE(:code, ''), COALESCE(:language, ''), COALESCE(:codec, ''), :bitrate, :now) "
        "ON CONFLICT(uuid) DO UPDATE SET "
        "name = CASE WHEN edited & 1 THEN name ELSE excluded.name END, "
        "url = CASE WHEN edited & 2 THEN url ELSE excluded.url END, "
        "tags = CASE WHEN edited & 4 THEN tags ELSE excluded.tags END, "
        "homepage = CASE WHEN edited & 16 THEN homepage ELSE excluded.homepage END, "
        "favicon = excluded.favicon, country = excluded.country, countrycode = excluded.countrycode, "
        "language = excluded.language, codec = excluded.codec, bitrate = excluded.bitrate, "
        "removed_at = NULL"_s);
    q.bindValue(u":uuid"_s, copy.uuid);
    q.bindValue(u":name"_s, copy.name);
    q.bindValue(u":url"_s, copy.url);
    q.bindValue(u":homepage"_s, copy.homepage);
    q.bindValue(u":favicon"_s, copy.favicon);
    q.bindValue(u":tags"_s, copy.tags);
    q.bindValue(u":country"_s, copy.country);
    q.bindValue(u":code"_s, copy.countryCode);
    q.bindValue(u":language"_s, copy.language);
    q.bindValue(u":codec"_s, copy.codec);
    q.bindValue(u":bitrate"_s, copy.bitrate);
    q.bindValue(u":now"_s, nowSeconds());
    if (!s.isValid() || !run(q)) {
        return 0;
    }
    const auto kept = stationByUuid(s.uuid);
    return kept ? kept->id : 0;
}

qint64 Library::addOwnStation(const NewStation& s)
{
    RADIOBOX_DB_GUARD();
    if (s.url.trimmed().isEmpty()) {
        return 0;
    }
    QSqlQuery q = m_connection->query();
    q.prepare(u"INSERT INTO stations (name, url, picture, tags, own, added_at) "
              "VALUES (COALESCE(?, ''), ?, COALESCE(?, ''), COALESCE(?, ''), 1, ?)"_s);
    q.addBindValue(s.name.trimmed().isEmpty() ? s.url.trimmed() : s.name.trimmed());
    q.addBindValue(s.url.trimmed());
    q.addBindValue(s.picture);
    q.addBindValue(s.tags);
    q.addBindValue(nowSeconds());
    if (!run(q)) {
        return 0;
    }
    const qint64 id = q.lastInsertId().toLongLong();
    addFavourite(id, s.folderId);
    return id;
}

bool Library::editStation(qint64 id, const Edit& edit)
{
    RADIOBOX_DB_GUARD();
    struct Change
    {
        const std::optional<QString>& value;
        QStringView column;
        int flag;
    };
    const std::array changes{Change{edit.name, u"name", EditedName}, Change{edit.url, u"url", EditedUrl},
                             Change{edit.tags, u"tags", EditedTags},
                             Change{edit.picture, u"picture", EditedPicture},
                             Change{edit.homepage, u"homepage", EditedHomepage}};
    Transaction transaction(*m_connection);
    for (const Change& c : changes) {
        if (!c.value) {
            continue;
        }
        if ((c.column == u"name" || c.column == u"url") && c.value->trimmed().isEmpty()) {
            return false;
        }
        QSqlQuery q = m_connection->query();
        q.prepare(
            u"UPDATE stations SET %1 = COALESCE(?, ''), edited = edited | ? WHERE id = ?"_s.arg(c.column));
        q.addBindValue(c.value->trimmed());
        q.addBindValue(c.flag);
        q.addBindValue(id);
        if (!run(q)) {
            return false;
        }
    }
    if (!transaction.commit()) {
        return false;
    }
    RADIOBOX_DB_DONE();
    Q_EMIT stationChanged(id);
    Q_EMIT favouritesChanged();
    return true;
}

bool Library::keepNameGiven(qint64 id, const QString& name)
{
    RADIOBOX_DB_GUARD();
    if (name.trimmed().isEmpty()) {
        return false;
    }
    QSqlQuery q = m_connection->query();
    q.prepare(u"UPDATE stations SET name = ?, edited = edited | ? WHERE id = ?"_s);
    q.addBindValue(name.trimmed());
    q.addBindValue(static_cast<int>(EditedName));
    q.addBindValue(id);
    return run(q);
}

bool Library::setLoudness(qint64 id, int percent)
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection->query();
    q.prepare(u"UPDATE stations SET loudness = ? WHERE id = ?"_s);
    q.addBindValue(std::clamp(percent, kMinLoudness, kMaxLoudness));
    q.addBindValue(id);
    if (!run(q)) {
        return false;
    }
    RADIOBOX_DB_DONE();
    Q_EMIT stationChanged(id);
    return true;
}

bool Library::removeOwnStation(qint64 id)
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection->query();
    q.prepare(u"UPDATE stations SET removed_at = ? WHERE id = ? AND own = 1"_s);
    q.addBindValue(nowSeconds());
    q.addBindValue(id);
    if (!run(q) || q.numRowsAffected() == 0) {
        return false;
    }
    removeFavourite(id);
    RADIOBOX_DB_DONE();
    Q_EMIT stationChanged(id);
    return true;
}

bool Library::isFavourite(qint64 id) const
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection->query();
    q.prepare(u"SELECT 1 FROM favourites WHERE station_id = ? AND removed_at IS NULL"_s);
    q.addBindValue(id);
    return run(q) && q.next();
}

bool Library::isFavouriteUuid(const QString& uuid) const
{
    RADIOBOX_DB_GUARD();
    const auto s = stationByUuid(uuid);
    return s && s->favourite;
}

int Library::nextPosition() const
{
    QSqlQuery q = m_connection->query();
    return q.exec(u"SELECT COALESCE(MAX(position), 0) + 1 FROM favourites"_s) && q.next() ? q.value(0).toInt()
                                                                                          : 1;
}

qint64 Library::addFavourite(const catalogue::Station& station, qint64 folderId)
{
    RADIOBOX_DB_GUARD();
    const qint64 id = remember(station);
    return id != 0 && addFavourite(id, folderId) ? id : 0;
}

bool Library::addFavourite(qint64 id, qint64 folderId)
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection->query();
    q.prepare(u"INSERT INTO favourites (station_id, folder_id, position, added_at) VALUES (?, ?, ?, ?) "
              "ON CONFLICT(station_id) DO UPDATE SET removed_at = NULL, "
              "folder_id = COALESCE(excluded.folder_id, folder_id)"_s);
    q.addBindValue(id);
    q.addBindValue(folderId > 0 ? QVariant(folderId) : QVariant(QMetaType::fromType<qint64>()));
    q.addBindValue(nextPosition());
    q.addBindValue(nowSeconds());
    if (!run(q)) {
        return false;
    }
    RADIOBOX_DB_DONE();
    Q_EMIT favouritesChanged();
    return true;
}

bool Library::removeFavourite(qint64 id)
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection->query();
    q.prepare(u"UPDATE favourites SET removed_at = ? WHERE station_id = ? AND removed_at IS NULL"_s);
    q.addBindValue(nowSeconds());
    q.addBindValue(id);
    if (!run(q) || q.numRowsAffected() == 0) {
        return false;
    }
    RADIOBOX_DB_DONE();
    Q_EMIT favouritesChanged();
    return true;
}

bool Library::undoRemove(qint64 id)
{
    RADIOBOX_DB_GUARD();
    Transaction transaction(*m_connection);
    QSqlQuery q = m_connection->query();
    q.prepare(u"UPDATE stations SET removed_at = NULL WHERE id = ?"_s);
    q.addBindValue(id);
    QSqlQuery f = m_connection->query();
    f.prepare(u"UPDATE favourites SET removed_at = NULL WHERE station_id = ?"_s);
    f.addBindValue(id);
    if (!run(q) || !run(f) || !transaction.commit()) {
        return false;
    }
    RADIOBOX_DB_DONE();
    Q_EMIT favouritesChanged();
    Q_EMIT stationChanged(id);
    return true;
}

QList<LibraryStation> Library::favourites(qint64 folderId) const
{
    RADIOBOX_DB_GUARD();
    const QString where = u"f.station_id IS NOT NULL AND s.removed_at IS NULL"_s +
                          (folderId > 0 ? u" AND f.folder_id = ?"_s : QString()) +
                          u" ORDER BY f.pinned DESC, f.position, s.id"_s;
    return selectStations(where, folderId > 0 ? QVariantList{folderId} : QVariantList{});
}

int Library::favouriteCount(qint64 folderId) const
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection->query();
    q.prepare(u"SELECT COUNT(*) FROM favourites f JOIN stations s ON s.id = f.station_id "
              "WHERE f.removed_at IS NULL AND s.removed_at IS NULL AND (? = 0 OR f.folder_id = ?)"_s);
    q.addBindValue(folderId);
    q.addBindValue(folderId);
    return run(q) && q.next() ? q.value(0).toInt() : 0;
}

bool Library::setPinned(qint64 id, bool pinned)
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection->query();
    q.prepare(u"UPDATE favourites SET pinned = ? WHERE station_id = ?"_s);
    q.addBindValue(pinned ? 1 : 0);
    q.addBindValue(id);
    if (!run(q)) {
        return false;
    }
    RADIOBOX_DB_DONE();
    Q_EMIT favouritesChanged();
    return true;
}

QList<qint64> Library::orderedIds(qint64 folderId) const
{
    // The ids alone, in favourites()'s order.
    QSqlQuery q = m_connection->query();
    q.prepare(u"SELECT f.station_id FROM favourites f JOIN stations s ON s.id = f.station_id "
              "WHERE f.removed_at IS NULL AND s.removed_at IS NULL AND (? = 0 OR f.folder_id = ?) "
              "ORDER BY f.pinned DESC, f.position, s.id"_s);
    q.addBindValue(folderId);
    q.addBindValue(folderId);
    QList<qint64> ids;
    if (run(q)) {
        while (q.next()) {
            ids.append(q.value(0).toLongLong());
        }
    }
    return ids;
}

bool Library::writeOrder(const QList<qint64>& ids)
{
    QHash<qint64, int> was;
    QSqlQuery now = m_connection->query();
    if (!now.exec(u"SELECT station_id, position FROM favourites"_s)) {
        Connection::logError(now);
        return false;
    }
    while (now.next()) {
        was.insert(now.value(0).toLongLong(), now.value(1).toInt());
    }
    Transaction transaction(*m_connection);
    QSqlQuery q = m_connection->query();
    q.prepare(u"UPDATE favourites SET position = ? WHERE station_id = ?"_s);
    // A move changes the places between where the station was and where it goes, no others.
    for (qsizetype i = 0; i < ids.size(); ++i) {
        const int position = static_cast<int>(i + 1);
        if (was.value(ids[i], -1) == position) {
            continue;
        }
        q.addBindValue(position);
        q.addBindValue(ids[i]);
        if (!run(q)) {
            return false;
        }
    }
    if (!transaction.commit()) {
        return false;
    }
    RADIOBOX_DB_DONE();
    Q_EMIT favouritesChanged();
    return true;
}

bool Library::moveFavourite(qint64 id, int index, qint64 folderId)
{
    RADIOBOX_DB_GUARD();
    QList<qint64> view = orderedIds(folderId);
    const qsizetype from = view.indexOf(id);
    if (from < 0) {
        return false;
    }
    const qsizetype to = std::clamp<qsizetype>(index, 0, view.size() - 1);
    view.move(from, to);
    // The folder's stations take the same places in the whole order that they had before.
    QList<qint64> all = orderedIds(0);
    qsizetype next = 0;
    for (qint64& slot : all) {
        if (view.contains(slot)) {
            slot = view[next++];
        }
    }
    return writeOrder(all);
}

bool Library::moveUp(qint64 id, qint64 folderId)
{
    RADIOBOX_DB_GUARD();
    const qsizetype at = orderedIds(folderId).indexOf(id);
    return at > 0 && moveFavourite(id, static_cast<int>(at - 1), folderId);
}

bool Library::moveDown(qint64 id, qint64 folderId)
{
    RADIOBOX_DB_GUARD();
    const QList<qint64> view = orderedIds(folderId);
    const qsizetype at = view.indexOf(id);
    return at >= 0 && at + 1 < view.size() && moveFavourite(id, static_cast<int>(at + 1), folderId);
}

bool Library::setFolder(qint64 id, qint64 folderId)
{
    RADIOBOX_DB_GUARD();
    QSqlQuery q = m_connection->query();
    q.prepare(u"UPDATE favourites SET folder_id = ? WHERE station_id = ?"_s);
    q.addBindValue(folderId > 0 ? QVariant(folderId) : QVariant(QMetaType::fromType<qint64>()));
    q.addBindValue(id);
    if (!run(q)) {
        return false;
    }
    RADIOBOX_DB_DONE();
    Q_EMIT favouritesChanged();
    Q_EMIT foldersChanged();
    return true;
}

bool Library::sortFavourites(Order order)
{
    RADIOBOX_DB_GUARD();
    const QString by =
        order == Order::Name
            ? u"s.name COLLATE NOCASE"_s
            : u"(SELECT COUNT(*) FROM station_history h WHERE h.station_id = s.id) DESC, s.name"_s;
    QSqlQuery q = m_connection->query();
    if (!q.exec(u"SELECT f.station_id FROM favourites f JOIN stations s ON s.id = f.station_id ORDER BY "_s +
                by)) {
        Connection::logError(q);
        return false;
    }
    QList<qint64> ids;
    while (q.next()) {
        ids.append(q.value(0).toLongLong());
    }
    return writeOrder(ids);
}

void Library::tidy()
{
    RADIOBOX_DB_GUARD();
    m_connection->execAll({
        u"DELETE FROM favourites WHERE removed_at IS NOT NULL"_s,
        u"DELETE FROM stations WHERE removed_at IS NOT NULL"_s,
        u"DELETE FROM stations WHERE id NOT IN (SELECT station_id FROM favourites) "
        "AND id NOT IN (SELECT station_id FROM station_history) "
        "AND id NOT IN (SELECT station_id FROM song_history WHERE station_id IS NOT NULL) AND own = 0 "
        "AND edited = 0 AND loudness = 0"_s,
    });
}

void Library::announceRestore()
{
    RADIOBOX_DB_GUARD();
    RADIOBOX_DB_DONE();
    Q_EMIT foldersChanged();
    Q_EMIT favouritesChanged();
    Q_EMIT m_history->stationsChanged();
    Q_EMIT m_history->songsChanged();
}

} // namespace radiobox::services::library
