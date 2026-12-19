#include "services/library/other_apps.h"

#include "core/db/connection.h"
#include "services/library/logging.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QVariant>

using namespace Qt::StringLiterals;

namespace radiobird::services::library::other_apps {

namespace {

constexpr QStringView kShortwave = u"Shortwave";
constexpr QStringView kTuner = u"Tuner";
constexpr QStringView kOlivia = u"Olivia";
constexpr std::array kTunerIds{u"io.github.tuner_labs.tuner", u"com.github.louis77.tuner"};
constexpr QStringView kOliviaDb = u"org.keshavnrj.ubuntu/Olivia/storeDatabase/hjkfdsll/hjkfdsll.db";

QString defaultDataHome()
{
    const QString xdg = qEnvironmentVariable("XDG_DATA_HOME");
    // Inside a Snap or Flatpak the variable names the sandbox's folder, not the user's.
    if (!xdg.isEmpty() && !qEnvironmentVariableIsSet("SNAP") && !qEnvironmentVariableIsSet("FLATPAK_ID")) {
        return xdg;
    }
    return QDir::homePath() + u"/.local/share"_s;
}

// Opens a copy of an SQLite file (with its log), so reading never changes the other app's file.
class SqliteCopy
{
public:
    explicit SqliteCopy(const QString& path)
    {
        if (!m_dir.isValid()) {
            return;
        }
        const QString copy = m_dir.filePath(u"copy.db"_s);
        if (!QFile::copy(path, copy)) {
            return;
        }
        QFile::copy(path + u"-wal"_s, copy + u"-wal"_s);
        m_open = m_connection.open(copy);
    }
    [[nodiscard]] bool isOpen() const { return m_open; }
    [[nodiscard]] QSqlQuery query() const { return m_connection.query(); }

private:
    QTemporaryDir m_dir;
    core::db::Connection m_connection;
    bool m_open = false;
};

formats::ImportResult failed(QStringView format, const QString& why)
{
    return formats::ImportResult{.format = format.toString(), .stations = {}, .error = why};
}

} // namespace

QStringList candidates(const QString& app, const QString& homeIn, const QString& dataHomeIn)
{
    const QString home = homeIn.isEmpty() ? QDir::homePath() : homeIn;
    const QString data = dataHomeIn.isEmpty()
                             ? (homeIn.isEmpty() ? defaultDataHome() : home + u"/.local/share"_s)
                             : dataHomeIn;
    QStringList paths;
    if (app == kShortwave) {
        const QString flatpak = home + u"/.var/app/de.haeckerfelix.Shortwave/data"_s;
        for (const QString& base :
             QStringList{data, flatpak, home + u"/snap/shortwave/current/.local/share"_s}) {
            paths << base + u"/shortwave/shortwave.db"_s << base + u"/Shortwave/Shortwave.db"_s;
        }
    } else if (app == kTuner) {
        for (const QStringView id : kTunerIds) {
            const QString flatpak = home + u"/.var/app/"_s + id + u"/data"_s;
            for (const QString& base : QStringList{data, flatpak}) {
                paths << base + u'/' + id + u"/starred.json"_s << base + u'/' + id + u"/favorites.json"_s;
            }
        }
    } else if (app == kOlivia) {
        paths << data + u'/' + kOliviaDb << home + u"/snap/olivia/current/.local/share/"_s + kOliviaDb;
    }
    return paths;
}

formats::ImportResult readShortwave(const QString& path)
{
    const SqliteCopy db(path);
    if (!db.isOpen()) {
        return failed(kShortwave, u"Shortwave's library cannot be read."_s);
    }
    QSqlQuery q = db.query();
    if (!q.exec(u"SELECT uuid, is_local, data FROM library"_s)) {
        return failed(kShortwave, u"Shortwave's library is in a form this version does not know."_s);
    }
    formats::ImportResult result;
    result.format = kShortwave.toString();
    while (q.next()) {
        const QJsonObject data = QJsonDocument::fromJson(q.value(2).toString().toUtf8()).object();
        formats::ImportedStation s;
        s.name = data.value(u"name"_s).toString().trimmed();
        s.url = data.value(u"url_resolved"_s).toString().trimmed();
        if (s.url.isEmpty()) {
            s.url = data.value(u"url"_s).toString().trimmed();
        }
        // A station of the directory may be kept as its id alone; the catalogue fills it in.
        if (!q.value(1).toBool()) {
            s.uuid = q.value(0).toString();
        }
        s.homepage = data.value(u"homepage"_s).toString();
        s.favicon = data.value(u"favicon"_s).toString();
        s.tags = data.value(u"tags"_s).toString();
        s.country = data.value(u"country"_s).toString();
        s.countryCode = data.value(u"countrycode"_s).toString();
        s.language = data.value(u"language"_s).toString();
        s.codec = data.value(u"codec"_s).toString();
        s.bitrate = data.value(u"bitrate"_s).toInt();
        if (!s.url.isEmpty() || !s.uuid.isEmpty()) {
            result.stations.append(s);
        }
    }
    return result;
}

formats::ImportResult readTuner(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return failed(kTuner, u"Tuner's favourites cannot be read."_s);
    }
    formats::ImportResult result = formats::readJson(file.readAll());
    result.format = kTuner.toString();
    return result;
}

formats::ImportResult readOlivia(const QString& path)
{
    const SqliteCopy db(path);
    QSqlQuery q = db.query();
    if (!db.isOpen() || !q.exec(u"SELECT title, url, lang, country FROM radio_favourite"_s)) {
        return failed(kOlivia, u"Olivia's saved stations cannot be read."_s);
    }
    formats::ImportResult result;
    result.format = kOlivia.toString();
    while (q.next()) {
        formats::ImportedStation s;
        s.name = q.value(0).toString().trimmed();
        s.url = q.value(1).toString().trimmed();
        s.language = q.value(2).toString().remove(u'(').remove(u')').trimmed();
        s.country = q.value(3).toString().trimmed();
        if (formats::isStreamAddress(s.url)) {
            result.stations.append(s);
        }
    }
    return result;
}

formats::ImportResult read(const Found& found)
{
    if (found.app == kShortwave) {
        return readShortwave(found.path);
    }
    if (found.app == kTuner) {
        return readTuner(found.path);
    }
    return readOlivia(found.path);
}

QList<Found> find(const QString& home, const QString& dataHome)
{
    QList<Found> result;
    for (const QStringView app : {kShortwave, kTuner, kOlivia}) {
        for (const QString& path : candidates(app.toString(), home, dataHome)) {
            if (!QFileInfo(path).isFile()) {
                continue;
            }
            Found found{.app = app.toString(), .path = path, .stations = 0};
            found.stations = static_cast<int>(read(found).stations.size());
            qCInfo(lcImport) << app << "keeps" << found.stations << "stations in" << path;
            result.append(found);
            break;
        }
    }
    return result;
}

} // namespace radiobird::services::library::other_apps
