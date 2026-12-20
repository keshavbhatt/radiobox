#pragma once

#include "services/catalogue/station.h"
#include "services/library/station_formats.h"

#include <QList>
#include <QString>

#include <functional>
#include <optional>

namespace radiobox::services::library {

class Library;

/// Stations from a file or another app into the library's favourites, and the favourites out
/// to a file.
namespace importer {

/// Finds a station of the directory by its radio-browser id (the catalogue's reader), to fill in
/// a station a source keeps as its id alone.
using Lookup = std::function<std::optional<catalogue::Station>(const QString& uuid)>;
/// Finds the station of the directory that plays from an address, for a station a source keeps
/// as its address alone (a playlist from another app).
using LookupAddress = std::function<std::optional<catalogue::Station>(const QString& url)>;

struct Options
{
    qint64 folderId = 0;            ///< where they go (0: no folder), unless keepFolders
    bool keepSourceFolders = false; ///< into folders named as in the source, made when missing
    Lookup lookup;
    LookupAddress lookupAddress;
};

struct Summary
{
    int added = 0;
    int alreadyThere = 0; ///< already favourites (same station, or same address): left out
    int unusable = 0;     ///< no address and not found by its id
    QList<qint64> addedIds;
};

/// How many of `stations` are favourites already, for "4 are already in your favourites".
/// `lookupAddress`, when given, finds a station kept by its address alone as the import will.
[[nodiscard]] int countAlreadyFavourite(const Library& library,
                                        const QList<formats::ImportedStation>& stations,
                                        const LookupAddress& lookupAddress = {});
Summary importStations(Library& library, const QList<formats::ImportedStation>& stations,
                       const Options& options);

/// The favourites (of one folder, or all) with their folder names, for the writers in formats.
[[nodiscard]] QList<formats::ExportedStation> favouritesForExport(const Library& library,
                                                                  qint64 folderId = 0);

} // namespace importer
} // namespace radiobox::services::library
