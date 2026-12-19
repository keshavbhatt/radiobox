#include "services/catalogue/seed_file.h"

#include "services/catalogue/logging.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

namespace radiobird::services::catalogue::seed {

namespace {

constexpr QLatin1StringView kMagic("#radiobird-seed");
constexpr QStringView kFileName = u"stations.seed";

struct Columns
{
    QHash<QByteArray, qsizetype> index;

    [[nodiscard]] QString text(const QList<QByteArrayView>& fields, const char* name) const
    {
        const qsizetype i = index.value(QByteArray(name), -1);
        return i >= 0 && i < fields.size() ? QString::fromUtf8(fields[i]) : QString();
    }
    [[nodiscard]] int number(const QList<QByteArrayView>& fields, const char* name) const
    {
        const qsizetype i = index.value(QByteArray(name), -1);
        return i >= 0 && i < fields.size() ? fields[i].toInt() : 0;
    }
};

Station stationOf(const QList<QByteArrayView>& f, const Columns& c)
{
    Station s;
    s.uuid = c.text(f, "stationuuid");
    s.name = c.text(f, "name");
    s.url = c.text(f, "url");
    s.urlResolved = c.text(f, "url_resolved");
    s.homepage = c.text(f, "homepage");
    s.favicon = c.text(f, "favicon");
    s.tags = c.text(f, "tags");
    s.country = c.text(f, "country");
    s.countryCode = c.text(f, "countrycode");
    s.state = c.text(f, "state");
    s.language = c.text(f, "language");
    s.languageCodes = c.text(f, "languagecodes");
    s.codec = c.text(f, "codec");
    s.bitrate = c.number(f, "bitrate");
    s.hls = c.number(f, "hls") != 0;
    s.votes = c.number(f, "votes");
    s.clickCount = c.number(f, "clickcount");
    s.clickTrend = c.number(f, "clicktrend");
    const qsizetype changed = c.index.value("lastchange", -1);
    s.lastChange = changed >= 0 && changed < f.size() ? f[changed].toLongLong() : 0;
    const QString lat = c.text(f, "geo_lat");
    const QString lon = c.text(f, "geo_long");
    s.hasGeo = !lat.isEmpty() && !lon.isEmpty();
    s.geoLat = lat.toDouble();
    s.geoLong = lon.toDouble();
    return s;
}

QList<QByteArrayView> split(QByteArrayView line)
{
    QList<QByteArrayView> fields;
    qsizetype start = 0;
    for (qsizetype i = 0; i <= line.size(); ++i) {
        if (i == line.size() || line[i] == '\t') {
            fields.append(line.sliced(start, i - start));
            start = i + 1;
        }
    }
    return fields;
}

} // namespace

bool read(const QString& path, int batchSize, const std::function<bool(const StationList&)>& handler,
          Info* info)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        qCWarning(lcCatalogue) << "no station list at" << path;
        return false;
    }
    const QByteArray data = qUncompress(file.readAll());
    file.close();
    QByteArrayView rest(data);
    auto nextLine = [&rest]() {
        const qsizetype end = rest.indexOf('\n');
        const QByteArrayView line = end < 0 ? rest : rest.first(end);
        rest = end < 0 ? QByteArrayView() : rest.sliced(end + 1);
        return line;
    };
    const QList<QByteArrayView> header = split(nextLine());
    if (header.size() < 3 || header[0] != kMagic || header[1].toInt() != kFormatVersion) {
        qCWarning(lcCatalogue) << path << "is not a station list this version reads";
        return false;
    }
    if (info != nullptr) {
        info->fetchedAt = header[2].toLongLong();
        info->stations = header.size() > 3 ? header[3].toInt() : 0;
    }
    Columns columns;
    const QList<QByteArrayView> names = split(nextLine());
    for (qsizetype i = 0; i < names.size(); ++i) {
        columns.index.insert(names[i].toByteArray(), i);
    }
    StationList batch;
    batch.reserve(batchSize);
    while (!rest.isEmpty()) {
        const QByteArrayView line = nextLine();
        if (line.isEmpty()) {
            continue;
        }
        Station s = stationOf(split(line), columns);
        if (s.isValid()) {
            batch.append(std::move(s));
        }
        if (batch.size() >= batchSize) {
            if (!handler(batch)) {
                return false;
            }
            batch.clear();
        }
    }
    return batch.isEmpty() || handler(batch);
}

QString bundledPath()
{
    const QString named = qEnvironmentVariable("RADIOBIRD_SEED");
    if (!named.isEmpty()) {
        return QFileInfo::exists(named) ? named : QString();
    }
    const QString beside = QDir(QCoreApplication::applicationDirPath()).filePath(kFileName.toString());
    if (QFileInfo::exists(beside)) {
        return beside;
    }
    // Installed: <prefix>/share/radiobird/stations.seed, found through the data folders.
    const QString installed =
        QStandardPaths::locate(QStandardPaths::GenericDataLocation, u"radiobird/"_s + kFileName);
    if (!installed.isEmpty()) {
        return installed;
    }
    const QString relative =
        QDir(QCoreApplication::applicationDirPath()).filePath(u"../share/radiobird/"_s + kFileName);
    return QFileInfo::exists(relative) ? QDir::cleanPath(relative) : QString();
}

} // namespace radiobird::services::catalogue::seed
