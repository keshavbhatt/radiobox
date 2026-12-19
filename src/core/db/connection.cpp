#include "core/db/connection.h"

#include "core/db/logging.h"

#include <QSqlError>
#include <QVariant>

#include <atomic>

using namespace Qt::StringLiterals;

namespace radiobird::core::db {

namespace {

QString nextConnectionName()
{
    static std::atomic_int counter{0};
    return u"radiobird-db-%1"_s.arg(++counter);
}

} // namespace

Connection::Connection()
    : m_name(nextConnectionName())
{}

Connection::~Connection()
{
    close();
}

bool Connection::open(const QString& path)
{
    close();
    m_path = path;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, m_name);
        db.setDatabaseName(path);
        if (!db.open()) {
            qCWarning(lcDb) << "cannot open" << path << db.lastError().text();
            return false;
        }
    }
    const bool memory = path == u":memory:"_s;
    return execAll({
        memory ? u"PRAGMA journal_mode = MEMORY"_s : u"PRAGMA journal_mode = WAL"_s,
        u"PRAGMA synchronous = NORMAL"_s,
        u"PRAGMA foreign_keys = ON"_s,
        u"PRAGMA busy_timeout = 5000"_s,
        u"PRAGMA temp_store = MEMORY"_s,
        // A large write leaves no large log file behind once it is checkpointed.
        u"PRAGMA journal_size_limit = 4194304"_s,
    });
}

void Connection::close()
{
    if (!QSqlDatabase::contains(m_name)) {
        return;
    }
    {
        QSqlDatabase db = QSqlDatabase::database(m_name, false);
        db.close();
    }
    QSqlDatabase::removeDatabase(m_name);
}

bool Connection::isOpen() const
{
    return QSqlDatabase::contains(m_name) && database().isOpen();
}

QSqlDatabase Connection::database() const
{
    return QSqlDatabase::database(m_name, false);
}

QSqlQuery Connection::query() const
{
    QSqlQuery q(database());
    q.setForwardOnly(true);
    return q;
}

bool Connection::exec(const QString& sql) const
{
    QSqlQuery q = query();
    if (!q.exec(sql)) {
        logError(q);
        return false;
    }
    return true;
}

bool Connection::execAll(const QStringList& statements) const
{
    for (const QString& sql : statements) {
        if (!exec(sql)) {
            return false;
        }
    }
    return true;
}

void Connection::logError(const QSqlQuery& query)
{
    qCWarning(lcDb) << query.lastError().text() << "in" << query.lastQuery().left(200);
}

int Connection::userVersion() const
{
    QSqlQuery q = query();
    if (q.exec(u"PRAGMA user_version"_s) && q.next()) {
        return q.value(0).toInt();
    }
    return -1;
}

bool Connection::setUserVersion(int version) const
{
    return exec(u"PRAGMA user_version = %1"_s.arg(version));
}

bool Connection::hasFts5() const
{
    QSqlQuery q = query();
    if (!q.exec(u"CREATE VIRTUAL TABLE temp.radiobird_fts5_probe USING fts5(x)"_s)) {
        return false;
    }
    exec(u"DROP TABLE temp.radiobird_fts5_probe"_s);
    return true;
}

Transaction::Transaction(const Connection& connection)
    : m_connection(connection)
    , m_active(connection.database().transaction())
{
    if (!m_active) {
        qCWarning(lcDb) << "cannot begin a transaction on" << connection.path();
    }
}

Transaction::~Transaction()
{
    if (m_active) {
        m_connection.database().rollback();
    }
}

bool Transaction::commit()
{
    if (!m_active) {
        return false;
    }
    m_active = false;
    if (!m_connection.database().commit()) {
        qCWarning(lcDb) << "commit failed on" << m_connection.path()
                        << m_connection.database().lastError().text();
        m_connection.database().rollback();
        return false;
    }
    return true;
}

bool migrate(const Connection& connection, const std::vector<MigrationStep>& steps)
{
    const int from = connection.userVersion();
    const auto target = static_cast<int>(steps.size());
    if (from < 0 || from > target) {
        qCWarning(lcDb) << connection.path() << "has schema version" << from << "and this build knows up to"
                        << target;
        return false;
    }
    for (int version = from; version < target; ++version) {
        Transaction transaction(connection);
        if (!transaction.isActive() || !steps[static_cast<std::size_t>(version)](connection) ||
            !connection.setUserVersion(version + 1) || !transaction.commit()) {
            qCWarning(lcDb) << "migration to version" << version + 1 << "failed on" << connection.path();
            return false;
        }
        qCInfo(lcDb) << connection.path() << "migrated to schema version" << version + 1;
    }
    return true;
}

} // namespace radiobird::core::db
