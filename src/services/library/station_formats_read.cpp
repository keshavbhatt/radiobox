#include "services/library/station_formats.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QStringList>
#include <QUrl>
#include <QXmlStreamReader>

#include <algorithm>
#include <array>

using namespace Qt::StringLiterals;

namespace radiobird::services::library::formats {

namespace {

constexpr qint64 kLargestFile = 64LL * 1024 * 1024;

QByteArray withoutMark(const QByteArray& data)
{
    return data.startsWith("\xEF\xBB\xBF") ? data.mid(3) : data;
}

QString decode(const QByteArray& data)
{
    const QByteArray bytes = withoutMark(data);
    const QString text = QString::fromUtf8(bytes);
    // Old M3U and PLS files are often Latin-1; a replacement character says it was not UTF-8.
    return text.contains(QChar::ReplacementCharacter) ? QString::fromLatin1(bytes) : text;
}

QStringList lines(const QByteArray& data)
{
    QStringList result;
    // The text must outlive the views split() returns into it.
    const QString text = decode(data);
    for (const QStringView line : QStringView(text).split(QRegularExpression(u"\r\n|\n|\r"_s))) {
        result.append(line.trimmed().toString());
    }
    return result;
}

QString attribute(const QString& text, QStringView name)
{
    static const QRegularExpression kAttribute(uR"re(([A-Za-z0-9_-]+)="([^"]*)")re"_s);
    auto it = kAttribute.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        if (m.capturedView(1).compare(name, Qt::CaseInsensitive) == 0) {
            return m.captured(2);
        }
    }
    return {};
}

// The first string member of `o` among `keys`.
QString member(const QJsonObject& o, std::initializer_list<QStringView> keys)
{
    for (const QStringView key : keys) {
        const QJsonValue v = o.value(key);
        if (v.isString() && !v.toString().trimmed().isEmpty()) {
            return v.toString().trimmed();
        }
    }
    return {};
}

ImportedStation fromJsonObject(const QJsonObject& o)
{
    ImportedStation s;
    // radio-browser's keys, Tuner's (url-resolved, favicon-url, title and location in its first
    // format) and plain {name, url} lists.
    s.name = member(o, {u"name", u"title"});
    s.url = member(o, {u"url_resolved", u"url-resolved", u"urlResolved", u"url", u"stream", u"streamUrl"});
    s.uuid = member(o, {u"stationuuid", u"uuid"});
    s.homepage = member(o, {u"homepage", u"website"});
    s.favicon = member(o, {u"favicon", u"favicon-url", u"favicon_url", u"image", u"logo"});
    s.tags = member(o, {u"tags"});
    s.country = member(o, {u"country", u"location"});
    s.countryCode = member(o, {u"countrycode"}).toUpper();
    s.language = member(o, {u"language"});
    s.codec = member(o, {u"codec"}).toUpper();
    s.bitrate = o.value(u"bitrate"_s).toInt();
    s.folder = member(o, {u"folder"});
    s.pinned = o.value(u"pinned"_s).toBool();
    return s;
}

void keepValid(ImportResult& result)
{
    QList<ImportedStation> kept;
    for (ImportedStation& s : result.stations) {
        if (!isStreamAddress(s.url) && s.uuid.isEmpty()) {
            ++result.skipped;
            continue;
        }
        if (s.name.isEmpty()) {
            s.name = QUrl(s.url).host();
        }
        kept.append(std::move(s));
    }
    result.stations = kept;
}

} // namespace

bool isStreamAddress(const QString& url)
{
    static constexpr std::array kSchemes{u"http", u"https", u"mms", u"mmsh", u"rtmp", u"rtsp", u"icyx"};
    const QUrl parsed(url.trimmed(), QUrl::StrictMode);
    const QString scheme = parsed.scheme().toLower();
    return parsed.isValid() && !parsed.host().isEmpty() &&
           std::find(kSchemes.begin(), kSchemes.end(), scheme) != kSchemes.end();
}

ImportResult readM3u(const QByteArray& data)
{
    ImportResult result;
    result.format = u"M3U"_s;
    ImportedStation pending;
    for (const QString& line : lines(data)) {
        if (line.isEmpty()) {
            continue;
        }
        if (line.startsWith(u"#EXTINF:"_s, Qt::CaseInsensitive)) {
            // #EXTINF:-1 tvg-logo="..." group-title="A, B",Name: the comma after the attributes.
            qsizetype comma = -1;
            bool quoted = false;
            for (qsizetype i = 0; i < line.size(); ++i) {
                if (line.at(i) == u'"') {
                    quoted = !quoted;
                } else if (line.at(i) == u',' && !quoted) {
                    comma = i;
                    break;
                }
            }
            pending.name = comma >= 0 ? line.mid(comma + 1).trimmed() : QString();
            const QString head = comma >= 0 ? line.left(comma) : line;
            pending.favicon = attribute(head, u"tvg-logo");
            pending.folder = attribute(head, u"group-title");
        } else if (line.startsWith(u"#EXT-X-MEDIA:"_s, Qt::CaseInsensitive)) {
            pending.uuid = attribute(line, u"STATIONUUID");
        } else if (line.startsWith(u"#EXTGRP:"_s, Qt::CaseInsensitive)) {
            pending.folder = line.mid(8).trimmed();
        } else if (!line.startsWith(u'#')) {
            pending.url = line;
            result.stations.append(std::exchange(pending, {}));
        }
    }
    keepValid(result);
    return result;
}

ImportResult readPls(const QByteArray& data)
{
    ImportResult result;
    result.format = u"PLS"_s;
    QMap<int, ImportedStation> entries;
    static const QRegularExpression kEntry(u"^(File|Title)(\\d+)\\s*=\\s*(.*)$"_s,
                                           QRegularExpression::CaseInsensitiveOption);
    for (const QString& line : lines(data)) {
        const QRegularExpressionMatch m = kEntry.match(line);
        if (!m.hasMatch()) {
            continue;
        }
        ImportedStation& s = entries[m.capturedView(2).toInt()];
        if (m.capturedView(1).compare(u"File", Qt::CaseInsensitive) == 0) {
            s.url = m.captured(3).trimmed();
        } else {
            s.name = m.captured(3).trimmed();
        }
    }
    result.stations = entries.values();
    keepValid(result);
    return result;
}

ImportResult readOpml(const QByteArray& data)
{
    ImportResult result;
    result.format = u"OPML"_s;
    QXmlStreamReader xml(data);
    QStringList folders; // the outlines without an address that hold the current one
    QList<bool> isFolder;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == u"outline") {
            const QXmlStreamAttributes a = xml.attributes();
            auto value = [&a](std::initializer_list<QStringView> names) {
                for (const QStringView n : names) {
                    for (const QXmlStreamAttribute& attr : a) {
                        if (attr.name().compare(n, Qt::CaseInsensitive) == 0 &&
                            !attr.value().trimmed().isEmpty()) {
                            return attr.value().trimmed().toString();
                        }
                    }
                }
                return QString();
            };
            const QString url = value({u"URL", u"xmlUrl", u"htmlUrl"});
            const QString name = value({u"text", u"title"});
            if (url.isEmpty()) {
                folders.append(name);
                isFolder.append(true);
                continue;
            }
            isFolder.append(false);
            ImportedStation s;
            s.name = name;
            s.url = url;
            s.uuid = value({u"stationuuid"});
            s.favicon = value({u"image", u"icon"});
            s.tags = value({u"tags", u"category"});
            s.homepage = value({u"homepage"});
            s.folder = folders.isEmpty() ? QString() : folders.last();
            result.stations.append(s);
        } else if (xml.isEndElement() && xml.name() == u"outline" && !isFolder.isEmpty()) {
            if (isFolder.takeLast()) {
                folders.removeLast();
            }
        }
    }
    if (xml.hasError() && result.stations.isEmpty()) {
        result.error = u"The file is not a list of stations Radiobird can read."_s;
        return result;
    }
    keepValid(result);
    return result;
}

ImportResult readJson(const QByteArray& data)
{
    ImportResult result;
    result.format = u"JSON"_s;
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(withoutMark(data), &error);
    if (error.error != QJsonParseError::NoError) {
        result.error = u"The file is not a list of stations Radiobird can read."_s;
        return result;
    }
    // A bare array (radio-browser, Tuner's first format), or an object holding "stations"
    // (Radiobird's export, Tuner's starred.json).
    const QJsonArray array = doc.isArray() ? doc.array() : doc.object().value(u"stations"_s).toArray();
    if (doc.isObject() && doc.object().value(u"file"_s).toString() == u"starred.json"_s) {
        result.format = u"Tuner"_s;
    }
    for (const QJsonValue& v : array) {
        result.stations.append(fromJsonObject(v.toObject()));
    }
    keepValid(result);
    return result;
}

ImportResult readFile(const QString& path)
{
    QFile file(path);
    if (QFileInfo(path).size() > kLargestFile || !file.open(QIODevice::ReadOnly)) {
        ImportResult unreadable;
        unreadable.error = u"The file cannot be read."_s;
        return unreadable;
    }
    const QByteArray data = file.readAll();
    const QByteArray head = withoutMark(data.left(512)).trimmed().toLower();
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (head.startsWith("[playlist]") || suffix == u"pls"_s) {
        return readPls(data);
    }
    if (head.startsWith("<?xml") || head.startsWith("<opml") || suffix == u"opml"_s || suffix == u"xml"_s) {
        return readOpml(data);
    }
    if (head.startsWith("[") || head.startsWith("{") || suffix == u"json"_s) {
        return readJson(data);
    }
    return readM3u(data);
}

} // namespace radiobird::services::library::formats
