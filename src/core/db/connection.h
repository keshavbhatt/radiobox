#pragma once

#include <QSqlDatabase>
#include <QSqlQuery>
#include <QString>
#include <QStringList>
#include <QStringView>

#include <functional>
#include <vector>

namespace radiobird::core::db {

/// One SQLite connection under a name of its own, removed again with the object. A connection
/// belongs to the thread that opened it; another thread opens its own on the same file. Files
/// are opened in WAL mode, so readers never wait for a writer.
class Connection
{
public:
    Connection();
    ~Connection();
    Q_DISABLE_COPY_MOVE(Connection)

    /// Opens (and creates) the file; ":memory:" for a private database.
    bool open(const QString& path);
    void close();
    [[nodiscard]] bool isOpen() const;
    [[nodiscard]] QString path() const { return m_path; }
    [[nodiscard]] QSqlDatabase database() const;

    /// A query on this connection, forward only (the cheap kind).
    [[nodiscard]] QSqlQuery query() const;
    /// Runs one statement; logs and returns false on an error.
    bool exec(const QString& sql) const;
    /// Runs statements in order and stops at the first error.
    bool execAll(const QStringList& statements) const;
    /// Logs a failed query with its statement.
    static void logError(const QSqlQuery& query);

    [[nodiscard]] int userVersion() const;
    bool setUserVersion(int version) const;

    /// Whether this SQLite was built with the FTS5 full-text index.
    [[nodiscard]] bool hasFts5() const;

private:
    QString m_name;
    QString m_path;
};

/// Rolls back unless committed.
class Transaction
{
public:
    explicit Transaction(const Connection& connection);
    ~Transaction();
    Q_DISABLE_COPY_MOVE(Transaction)

    [[nodiscard]] bool isActive() const { return m_active; }
    bool commit();

private:
    const Connection& m_connection;
    bool m_active = false;
};

/// Brings a database from its PRAGMA user_version up to steps.size(): step i takes version i to
/// i + 1, each in its own transaction. A database newer than the steps is refused (false).
using MigrationStep = std::function<bool(const Connection&)>;
bool migrate(const Connection& connection, const std::vector<MigrationStep>& steps);

} // namespace radiobird::core::db
