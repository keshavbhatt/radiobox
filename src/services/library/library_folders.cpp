#include "services/library/library.h"

#include "core/db/connection.h"
#include "core/db/gui_guard.h"

#include <QSqlQuery>
#include <QVariant>

using namespace Qt::StringLiterals;

// The favourites' folders: the part of Library that names, orders and removes them.
namespace radiobird::services::library {

using core::db::Connection;
using core::db::Transaction;

namespace {

bool run(QSqlQuery& q)
{
    if (!q.exec()) {
        Connection::logError(q);
        return false;
    }
    return true;
}

} // namespace

QList<Folder> Library::folders() const
{
    RADIOBIRD_DB_GUARD();
    QSqlQuery q = m_connection->query();
    QList<Folder> result;
    if (!q.exec(u"SELECT d.id, d.name, d.position, (SELECT COUNT(*) FROM favourites f JOIN stations s "
                "ON s.id = f.station_id WHERE f.folder_id = d.id AND f.removed_at IS NULL AND s.removed_at "
                "IS NULL) "
                "FROM folders d ORDER BY d.position, d.id"_s)) {
        Connection::logError(q);
        return result;
    }
    while (q.next()) {
        result.append(Folder{.id = q.value(0).toLongLong(),
                             .name = q.value(1).toString(),
                             .position = q.value(2).toInt(),
                             .stations = q.value(3).toInt()});
    }
    return result;
}

qint64 Library::addFolder(const QString& name)
{
    RADIOBIRD_DB_GUARD();
    if (name.trimmed().isEmpty()) {
        return 0;
    }
    QSqlQuery q = m_connection->query();
    q.prepare(
        u"INSERT INTO folders (name, position) VALUES (?, (SELECT COALESCE(MAX(position), 0) + 1 FROM folders))"_s);
    q.addBindValue(name.trimmed());
    if (!run(q)) {
        return 0;
    }
    RADIOBIRD_DB_DONE();
    Q_EMIT foldersChanged();
    return q.lastInsertId().toLongLong();
}

qint64 Library::folderNamed(const QString& name)
{
    RADIOBIRD_DB_GUARD();
    for (const Folder& f : folders()) {
        if (f.name.compare(name.trimmed(), Qt::CaseInsensitive) == 0) {
            return f.id;
        }
    }
    return addFolder(name);
}

bool Library::renameFolder(qint64 id, const QString& name)
{
    RADIOBIRD_DB_GUARD();
    QSqlQuery q = m_connection->query();
    q.prepare(u"UPDATE folders SET name = ? WHERE id = ?"_s);
    q.addBindValue(name.trimmed());
    q.addBindValue(id);
    if (name.trimmed().isEmpty() || !run(q)) {
        return false;
    }
    RADIOBIRD_DB_DONE();
    Q_EMIT foldersChanged();
    return true;
}

bool Library::removeFolder(qint64 id)
{
    RADIOBIRD_DB_GUARD();
    QSqlQuery q = m_connection->query();
    q.prepare(u"DELETE FROM folders WHERE id = ?"_s);
    q.addBindValue(id);
    if (!run(q)) {
        return false;
    }
    RADIOBIRD_DB_DONE();
    Q_EMIT foldersChanged();
    Q_EMIT favouritesChanged();
    return true;
}

bool Library::moveFolder(qint64 id, int index)
{
    RADIOBIRD_DB_GUARD();
    QList<qint64> ids;
    for (const Folder& f : folders()) {
        ids.append(f.id);
    }
    const qsizetype from = ids.indexOf(id);
    if (from < 0) {
        return false;
    }
    ids.move(from, std::clamp<qsizetype>(index, 0, ids.size() - 1));
    Transaction transaction(*m_connection);
    QSqlQuery q = m_connection->query();
    q.prepare(u"UPDATE folders SET position = ? WHERE id = ?"_s);
    for (qsizetype i = 0; i < ids.size(); ++i) {
        q.addBindValue(static_cast<int>(i + 1));
        q.addBindValue(ids[i]);
        if (!run(q)) {
            return false;
        }
    }
    if (!transaction.commit()) {
        return false;
    }
    RADIOBIRD_DB_DONE();
    Q_EMIT foldersChanged();
    return true;
}

} // namespace radiobird::services::library
