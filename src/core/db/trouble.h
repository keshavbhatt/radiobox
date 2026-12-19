#pragma once

#include <QString>

namespace radiobird::core::db {

/// Why a database file could not be opened as it should.
enum class Trouble
{
    None,
    /// Not an SQLite file any more, or its pages do not hold together.
    Damaged,
    /// Written by a newer version of the app: its schema version is past the one known here.
    Newer,
    /// Another program holds it locked.
    Busy,
    /// Its folder or the file cannot be written (no permission, a full disk, a read-only disk).
    Unwritable,
};

/// Looks at a file that failed to open, without changing it: what is wrong with it.
/// `knownVersion` is the newest schema version this build knows.
[[nodiscard]] Trouble diagnose(const QString& path, int knownVersion);

/// Whether the file's pages hold together (PRAGMA quick_check), read on a connection of its own.
[[nodiscard]] bool looksWhole(const QString& path);

/// Moves a damaged or unknown database out of the way, with its write-ahead log, as
/// "<file>.<why>-<yyyyMMdd-HHmmss>" beside it, so nothing the user had is deleted. Returns the
/// new name, or an empty string when it could not be moved.
QString setAside(const QString& path, QStringView why);

} // namespace radiobird::core::db
