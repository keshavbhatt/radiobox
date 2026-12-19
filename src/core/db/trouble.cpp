#include "core/db/trouble.h"

#include "core/db/logging.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

#include <atomic>

using namespace Qt::StringLiterals;

namespace radiobird::core::db {

namespace {

// SQLite's primary result codes, as QSqlError::nativeErrorCode() gives them.
constexpr int kBusy = 5;
constexpr int kLocked = 6;
constexpr int kReadOnly = 8;
constexpr int kIoError = 10;
constexpr int kCorrupt = 11;
constexpr int kFull = 13;
constexpr int kCantOpen = 14;
constexpr int kNotADatabase = 26;

int primaryCode(const QSqlError& error)
{
    bool ok = false;
    const int code = error.nativeErrorCode().toInt(&ok);
    return ok ? code & 0xff : -1;
}

Trouble troubleOf(const QSqlError& error)
{
    switch (primaryCode(error)) {
    case kBusy:
    case kLocked:
        return Trouble::Busy;
    case kReadOnly:
    case kFull:
    case kCantOpen:
    case kIoError:
        return Trouble::Unwritable;
    case kCorrupt:
    case kNotADatabase:
        return Trouble::Damaged;
    default:
        return Trouble::None;
    }
}

/// A plain connection of its own, removed again with the object, that waits for no lock.
class Probe
{
public:
    explicit Probe(const QString& path)
        : m_name(u"radiobird-probe-%1"_s.arg(++s_counter))
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(u"QSQLITE"_s, m_name);
        db.setDatabaseName(path);
        db.setConnectOptions(u"QSQLITE_BUSY_TIMEOUT=200"_s);
        m_open = db.open();
        if (!m_open) {
            m_error = db.lastError();
        }
    }
    ~Probe()
    {
        {
            QSqlDatabase db = QSqlDatabase::database(m_name, false);
            db.close();
        }
        QSqlDatabase::removeDatabase(m_name);
    }
    Q_DISABLE_COPY_MOVE(Probe)

    [[nodiscard]] bool isOpen() const { return m_open; }
    [[nodiscard]] QSqlError error() const { return m_error; }
    /// The first value the statement gives; an invalid QVariant and error() set when it fails.
    QVariant first(const QString& sql)
    {
        QSqlQuery q(QSqlDatabase::database(m_name, false));
        if (!q.exec(sql)) {
            m_error = q.lastError();
            return {};
        }
        return q.next() ? q.value(0) : QVariant(u""_s);
    }

private:
    static inline std::atomic_int s_counter{0};
    QString m_name;
    bool m_open = false;
    QSqlError m_error;
};

} // namespace

bool looksWhole(const QString& path)
{
    Probe probe(path);
    return probe.isOpen() && probe.first(u"PRAGMA quick_check(1)"_s).toString() == u"ok";
}

Trouble diagnose(const QString& path, int knownVersion)
{
    const QFileInfo file(path);
    const QFileInfo folder(file.absolutePath());
    if (!folder.exists() || !folder.isWritable() || (file.exists() && !file.isWritable())) {
        return Trouble::Unwritable;
    }
    Probe probe(path);
    if (!probe.isOpen()) {
        const Trouble trouble = troubleOf(probe.error());
        return trouble == Trouble::None ? Trouble::Unwritable : trouble;
    }
    const QVariant version = probe.first(u"PRAGMA user_version"_s);
    if (!version.isValid()) {
        const Trouble trouble = troubleOf(probe.error());
        return trouble == Trouble::None ? Trouble::Damaged : trouble;
    }
    if (version.toInt() > knownVersion) {
        return Trouble::Newer;
    }
    const QVariant check = probe.first(u"PRAGMA quick_check(1)"_s);
    if (!check.isValid()) {
        const Trouble trouble = troubleOf(probe.error());
        return trouble == Trouble::None ? Trouble::Damaged : trouble;
    }
    if (check.toString() != u"ok") {
        return Trouble::Damaged;
    }
    // Readable and whole: what failed was a write.
    if (!probe.first(u"BEGIN IMMEDIATE"_s).isValid()) {
        const Trouble trouble = troubleOf(probe.error());
        return trouble == Trouble::None ? Trouble::Unwritable : trouble;
    }
    probe.first(u"ROLLBACK"_s);
    return Trouble::None;
}

QString setAside(const QString& path, QStringView why)
{
    const QString stamp = QDateTime::currentDateTime().toString(u"yyyyMMdd-HHmmss"_s);
    QString kept = path + u'.' + why + u'-' + stamp;
    for (int n = 2; QFileInfo::exists(kept); ++n) {
        kept = path + u'.' + why + u'-' + stamp + u'-' + QString::number(n);
    }
    if (QFileInfo::exists(path) && !QFile::rename(path, kept)) {
        qCWarning(lcDb) << "cannot move" << path << "out of the way";
        return {};
    }
    // The log belongs to the file it was written for; the shared-memory index is rebuilt.
    if (QFileInfo::exists(path + u"-wal"_s)) {
        QFile::rename(path + u"-wal"_s, kept + u"-wal"_s);
    }
    QFile::remove(path + u"-shm"_s);
    qCWarning(lcDb) << path << "kept as" << kept;
    return kept;
}

} // namespace radiobird::core::db
