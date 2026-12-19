#pragma once

#include "services/library/library_types.h"

#include <QSqlQuery>
#include <QString>

namespace radiobird::core::db {
class Connection;
}

/// The library's SQLite schema and its migrations.
namespace radiobird::services::library::schema {

/// Opens and migrates (PRAGMA user_version) the library database.
bool open(core::db::Connection& connection, const QString& path);

/// The station columns, for "SELECT <columns> FROM stations s LEFT JOIN favourites f ...".
[[nodiscard]] QString selectColumns();
[[nodiscard]] LibraryStation readStation(const QSqlQuery& query, int first = 0);

} // namespace radiobird::services::library::schema
