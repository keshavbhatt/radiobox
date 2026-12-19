#pragma once

#include "services/library/library_types.h"

#include <QByteArray>
#include <QList>
#include <QString>

/// Station lists in the formats other players and radio apps read and write: M3U and M3U8, PLS,
/// OPML, and JSON (radio-browser's station objects, Radiobird's own export, Tuner's starred.json).
namespace radiobird::services::library::formats {

/// A station read from a file or another app, before it joins the library.
struct ImportedStation
{
    QString name;
    QString url;
    QString uuid; ///< radio-browser's, when the source has it
    QString homepage;
    QString favicon;
    QString tags;
    QString country;
    QString countryCode;
    QString language;
    QString codec;
    int bitrate = 0;
    QString folder; ///< the folder it was in, when the source has folders
    bool pinned = false; ///< pinned to the top of the favourites (Radiobird's own list)
};

struct ImportResult
{
    QString format; ///< "M3U", "PLS", "OPML", "JSON", "Shortwave", "Tuner", "Olivia"
    QList<ImportedStation> stations;
    QString error; ///< why nothing could be read; empty when it worked
    int skipped = 0; ///< entries left out: no address a radio can play
    [[nodiscard]] bool ok() const { return error.isEmpty(); }
};

[[nodiscard]] ImportResult readM3u(const QByteArray& data);
[[nodiscard]] ImportResult readPls(const QByteArray& data);
[[nodiscard]] ImportResult readOpml(const QByteArray& data);
[[nodiscard]] ImportResult readJson(const QByteArray& data);
/// By the file's content (and its name when the content does not tell).
[[nodiscard]] ImportResult readFile(const QString& path);

/// A station for export: the folder name it is in, empty for none.
struct ExportedStation
{
    LibraryStation station;
    QString folder;
};

/// #EXTM3U with #EXTINF names, and the radio-browser id on an #EXT-X-MEDIA:STATIONUUID line (as
/// Tuner writes it), so another app can find the station again.
[[nodiscard]] QByteArray writeM3u(const QList<ExportedStation>& stations);
[[nodiscard]] QByteArray writePls(const QList<ExportedStation>& stations);
/// OPML 2.0, one outline per folder holding its stations.
[[nodiscard]] QByteArray writeOpml(const QList<ExportedStation>& stations, const QString& title);
/// {"format": "radiobird-stations", "version": 1, "stations": [radio-browser style objects + "folder"
/// and "pinned"]}, in the favourites' order.
[[nodiscard]] QByteArray writeJson(const QList<ExportedStation>& stations);

/// The plain address of a playlist line: trimmed, only http, https, mms, rtmp, rtsp, icyx.
[[nodiscard]] bool isStreamAddress(const QString& url);

} // namespace radiobird::services::library::formats
