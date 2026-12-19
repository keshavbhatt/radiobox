#include "services/library/station_formats.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QXmlStreamWriter>

using namespace Qt::StringLiterals;

namespace radiobird::services::library::formats {

namespace {

// A name on one line, as the playlist formats need it.
QString oneLine(const QString& text)
{
    return text.simplified();
}

QString logo(const LibraryStation& s)
{
    return s.picture.isEmpty() ? s.favicon : QString();
}

} // namespace

QByteArray writeM3u(const QList<ExportedStation>& stations)
{
    QString out = u"#EXTM3U\n#EXTENC:UTF-8\n#PLAYLIST:Radiobird\n"_s;
    for (const ExportedStation& e : stations) {
        const LibraryStation& s = e.station;
        out += u'\n';
        if (!s.uuid.isEmpty()) {
            out += u"#EXT-X-MEDIA:STATIONUUID=\"%1\"\n"_s.arg(s.uuid);
        }
        QString attributes;
        if (!logo(s).isEmpty()) {
            attributes += u" tvg-logo=\"%1\""_s.arg(QString(logo(s)).remove(u'"'));
        }
        if (!e.folder.isEmpty()) {
            attributes += u" group-title=\"%1\""_s.arg(QString(e.folder).remove(u'"'));
        }
        out += u"#EXTINF:-1%1,%2\n%3\n"_s.arg(attributes, oneLine(s.name), s.url.trimmed());
    }
    return out.toUtf8();
}

QByteArray writePls(const QList<ExportedStation>& stations)
{
    QString out = u"[playlist]\n"_s;
    for (qsizetype i = 0; i < stations.size(); ++i) {
        const LibraryStation& s = stations[i].station;
        out += u"File%1=%2\nTitle%1=%3\nLength%1=-1\n"_s.arg(i + 1).arg(s.url.trimmed(), oneLine(s.name));
    }
    out += u"NumberOfEntries=%1\nVersion=2\n"_s.arg(stations.size());
    return out.toUtf8();
}

QByteArray writeOpml(const QList<ExportedStation>& stations, const QString& title)
{
    QByteArray data;
    QXmlStreamWriter xml(&data);
    xml.setAutoFormatting(true);
    xml.setAutoFormattingIndent(2);
    xml.writeStartDocument();
    xml.writeStartElement(u"opml"_s);
    xml.writeAttribute(u"version"_s, u"2.0"_s);
    xml.writeStartElement(u"head"_s);
    xml.writeTextElement(u"title"_s, title);
    xml.writeEndElement();
    xml.writeStartElement(u"body"_s);
    // Stations in no folder first, then one outline per folder, in the order they come.
    QStringList order{QString()};
    for (const ExportedStation& e : stations) {
        if (!order.contains(e.folder)) {
            order.append(e.folder);
        }
    }
    for (const QString& folder : std::as_const(order)) {
        if (!folder.isEmpty()) {
            xml.writeStartElement(u"outline"_s);
            xml.writeAttribute(u"text"_s, folder);
        }
        for (const ExportedStation& e : stations) {
            if (e.folder != folder) {
                continue;
            }
            const LibraryStation& s = e.station;
            xml.writeEmptyElement(u"outline"_s);
            xml.writeAttribute(u"type"_s, u"audio"_s);
            xml.writeAttribute(u"text"_s, oneLine(s.name));
            xml.writeAttribute(u"URL"_s, s.url.trimmed());
            if (!s.uuid.isEmpty()) {
                xml.writeAttribute(u"stationuuid"_s, s.uuid);
            }
            if (!logo(s).isEmpty()) {
                xml.writeAttribute(u"image"_s, logo(s));
            }
            if (!s.tags.isEmpty()) {
                xml.writeAttribute(u"tags"_s, s.tags);
            }
            if (!s.homepage.isEmpty()) {
                xml.writeAttribute(u"homepage"_s, s.homepage);
            }
        }
        if (!folder.isEmpty()) {
            xml.writeEndElement();
        }
    }
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndDocument();
    return data;
}

QByteArray writeJson(const QList<ExportedStation>& stations)
{
    QJsonArray list;
    for (const ExportedStation& e : stations) {
        const LibraryStation& s = e.station;
        QJsonObject o{{u"name"_s, s.name},
                      {u"url"_s, s.url},
                      {u"homepage"_s, s.homepage},
                      {u"favicon"_s, s.favicon},
                      {u"tags"_s, s.tags},
                      {u"country"_s, s.country},
                      {u"countrycode"_s, s.countryCode},
                      {u"language"_s, s.language},
                      {u"codec"_s, s.codec},
                      {u"bitrate"_s, s.bitrate}};
        if (!s.uuid.isEmpty()) {
            o.insert(u"stationuuid"_s, s.uuid);
        }
        if (!e.folder.isEmpty()) {
            o.insert(u"folder"_s, e.folder);
        }
        if (s.pinned) {
            o.insert(u"pinned"_s, true);
        }
        list.append(o);
    }
    const QJsonObject root{{u"format"_s, u"radiobird-stations"_s}, {u"version"_s, 1}, {u"stations"_s, list}};
    return QJsonDocument(root).toJson(QJsonDocument::Indented);
}

} // namespace radiobird::services::library::formats
