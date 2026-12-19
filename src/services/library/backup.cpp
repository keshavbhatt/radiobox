#include "services/library/backup.h"

#include "core/db/connection.h"
#include "services/library/library.h"
#include "services/library/logging.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QStringList>
#include <QVariant>

#include <array>

using namespace Qt::StringLiterals;

namespace radiobird::services::library::backup {

namespace {

using core::db::Connection;

constexpr QStringView kFormat = u"radiobird-backup";
// Parents before children, so the foreign keys hold while restoring.
constexpr std::array<QStringView, 5> kTables{u"stations", u"folders", u"favourites", u"station_history",
                                             u"song_history"};
constexpr qint64 kLargestPicture = 2LL * 1024 * 1024;

QJsonArray dumpTable(const Connection& c, QStringView table)
{
    QJsonArray rows;
    QSqlQuery q = c.query();
    if (!q.exec(u"SELECT * FROM "_s + table)) {
        Connection::logError(q);
        return rows;
    }
    while (q.next()) {
        const QSqlRecord record = q.record();
        QJsonObject row;
        for (int i = 0; i < record.count(); ++i) {
            const QVariant v = record.value(i);
            row.insert(record.fieldName(i),
                       v.isNull() ? QJsonValue(QJsonValue::Null) : QJsonValue::fromVariant(v));
        }
        rows.append(row);
    }
    return rows;
}

QStringList columnsOf(const Connection& c, QStringView table)
{
    QStringList columns;
    QSqlQuery q = c.query();
    if (q.exec(u"PRAGMA table_info(%1)"_s.arg(table))) {
        while (q.next()) {
            columns << q.value(1).toString();
        }
    }
    return columns;
}

// Rows written back with the columns this version knows; others are left out, missing ones
// take their defaults.
bool loadTable(const Connection& c, QStringView table, const QJsonArray& rows)
{
    const QStringList known = columnsOf(c, table);
    for (const QJsonValue& value : rows) {
        const QJsonObject row = value.toObject();
        QStringList columns;
        QVariantList values;
        for (auto it = row.begin(); it != row.end(); ++it) {
            if (known.contains(it.key())) {
                columns << it.key();
                // JSON numbers are doubles; whole ones go back as integers, null as NULL.
                const QJsonValue v = it.value();
                if (v.isNull()) {
                    values << QVariant(QMetaType::fromType<qint64>());
                } else if (v.isDouble() && v.toDouble() == static_cast<double>(v.toInteger())) {
                    values << QVariant(v.toInteger());
                } else {
                    values << v.toVariant();
                }
            }
        }
        if (columns.isEmpty()) {
            continue;
        }
        QSqlQuery q = c.query();
        q.prepare(u"INSERT INTO %1 (%2) VALUES (%3)"_s.arg(table, columns.join(u", "),
                                                           QStringList(columns.size(), u"?"_s).join(u", ")));
        for (const QVariant& v : std::as_const(values)) {
            q.addBindValue(v);
        }
        if (!q.exec()) {
            Connection::logError(q);
            return false;
        }
    }
    return true;
}

/// Whether `path` is a file inside `dir`, links followed: the only pictures a backup carries
/// and the only ones a restore keeps are the library's own, never another file of the computer.
bool insideFolder(const QString& path, const QString& dir)
{
    if (path.isEmpty() || dir.isEmpty()) {
        return false;
    }
    const QString folder = QDir(dir).canonicalPath();
    const QString file = QFileInfo(path).canonicalFilePath();
    return !folder.isEmpty() && !file.isEmpty() && file.startsWith(folder + u'/') && QFileInfo(file).isFile();
}

QJsonObject pictures(const QJsonArray& stations, const QString& pictureDir)
{
    QJsonObject result;
    for (const QJsonValue& v : stations) {
        const QJsonObject s = v.toObject();
        const QString path = s.value(u"picture"_s).toString();
        if (!insideFolder(path, pictureDir)) {
            continue;
        }
        QFile file(path);
        if (QFileInfo(path).size() > kLargestPicture || !file.open(QIODevice::ReadOnly)) {
            continue;
        }
        result.insert(QString::number(s.value(u"id"_s).toInteger()),
                      QJsonObject{{u"name"_s, QFileInfo(path).fileName()},
                                  {u"data"_s, QString::fromLatin1(file.readAll().toBase64())}});
    }
    return result;
}

bool writePictures(const Connection& c, const QJsonObject& pictures, const QString& dir)
{
    // The paths in the backup's own rows name files of the computer it was made on, or any
    // file at all: every station starts with its own picture, and gets one written here.
    if (!c.exec(u"UPDATE stations SET picture = ''"_s)) {
        return false;
    }
    if (pictures.isEmpty() || dir.isEmpty()) {
        return true;
    }
    QDir().mkpath(dir);
    QSqlQuery q = c.query();
    q.prepare(u"UPDATE stations SET picture = ? WHERE id = ?"_s);
    static const QRegularExpression kId(u"^\\d{1,18}$"_s);
    for (auto it = pictures.begin(); it != pictures.end(); ++it) {
        // The key becomes part of a file name: a station id, nothing that could leave the folder.
        if (!kId.match(it.key()).hasMatch()) {
            continue;
        }
        const QJsonObject p = it.value().toObject();
        const QByteArray data = QByteArray::fromBase64(p.value(u"data"_s).toString().toLatin1());
        if (data.size() > kLargestPicture) {
            continue;
        }
        const QString path =
            QDir(dir).filePath(it.key() + u'-' + QFileInfo(p.value(u"name"_s).toString()).fileName());
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size()) {
            continue;
        }
        file.close();
        q.addBindValue(path);
        q.addBindValue(it.key().toLongLong());
        if (!q.exec()) {
            Connection::logError(q);
        }
    }
    return true;
}

} // namespace

QByteArray make(const Library& library, const Extras& extras, const QString& pictureDir)
{
    const Connection& c = library.connection();
    QJsonObject tables;
    for (const QStringView table : kTables) {
        tables.insert(table.toString(), dumpTable(c, table));
    }
    const QJsonObject root{
        {u"format"_s, kFormat.toString()},
        {u"version"_s, kFormatVersion},
        {u"libraryVersion"_s, c.userVersion()},
        {u"app"_s, QCoreApplication::applicationVersion()},
        {u"createdAt"_s, QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
        {u"library"_s, tables},
        {u"pictures"_s, pictures(tables.value(u"stations"_s).toArray(), pictureDir)},
        {u"settings"_s, extras.settings},
        {u"equalizerPresets"_s, QString::fromLatin1(extras.equalizerPresets.toBase64())},
        {u"hiddenStations"_s, extras.hiddenStations},
    };
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

Restored restore(Library& library, const QByteArray& data, const QString& pictureDir)
{
    Restored result;
    QJsonParseError error{};
    const QJsonObject root = QJsonDocument::fromJson(data, &error).object();
    if (error.error != QJsonParseError::NoError) {
        result.error = data.contains(kFormat.toUtf8()) ? u"This backup is damaged or cut short, so nothing was changed."_s
                                                       : u"This is not a Radiobird backup."_s;
        return result;
    }
    if (root.value(u"format"_s).toString() != kFormat) {
        result.error = u"This is not a Radiobird backup."_s;
        return result;
    }
    if (root.value(u"version"_s).toInt() > kFormatVersion) {
        result.error = u"This backup was made by a newer Radiobird. Update Radiobird to restore it."_s;
        return result;
    }
    const QJsonObject tables = root.value(u"library"_s).toObject();
    // A backup missing a part would empty it here: nothing is replaced unless every part is there.
    for (const QStringView table : kTables) {
        if (!tables.value(table).isArray()) {
            result.error = u"This backup is incomplete, so nothing was changed."_s;
            return result;
        }
    }
    const Connection& c = library.connection();
    {
        core::db::Transaction transaction(c);
        for (auto it = kTables.rbegin(); it != kTables.rend(); ++it) {
            if (!c.exec(u"DELETE FROM "_s + *it)) {
                result.error = u"The library could not be replaced."_s;
                return result;
            }
        }
        for (const QStringView table : kTables) {
            if (!loadTable(c, table, tables.value(table.toString()).toArray())) {
                result.error = u"The backup could not be read in full; nothing was changed."_s;
                return result;
            }
        }
        if (!writePictures(c, root.value(u"pictures"_s).toObject(), pictureDir) || !transaction.commit()) {
            result.error = u"The library could not be replaced."_s;
            return result;
        }
    }
    result.ok = true;
    result.extras.settings = root.value(u"settings"_s).toObject();
    result.extras.equalizerPresets =
        QByteArray::fromBase64(root.value(u"equalizerPresets"_s).toString().toLatin1());
    result.extras.hiddenStations = root.value(u"hiddenStations"_s).toArray();
    result.favourites = library.favouriteCount();
    result.songs = static_cast<int>(tables.value(u"song_history"_s).toArray().size());
    qCInfo(lcLibrary) << "backup restored:" << result.favourites << "favourites," << result.songs << "songs";
    library.announceRestore();
    return result;
}

} // namespace radiobird::services::library::backup
