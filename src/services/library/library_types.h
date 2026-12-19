#pragma once

#include "services/catalogue/station.h"

#include <QDateTime>
#include <QList>
#include <QString>

namespace radiobird::services::library {

/// What the user changed on a station; those fields stay as the user left them when the
/// directory's copy changes.
enum EditedField : int
{
    EditedName = 1 << 0,
    EditedUrl = 1 << 1,
    EditedTags = 1 << 2,
    EditedPicture = 1 << 3,
    EditedHomepage = 1 << 4,
};

/// A station the library keeps: a copy of what is needed to show and play it, so a favourite
/// still plays when the station has left the directory, plus the user's own changes.
struct LibraryStation
{
    qint64 id = 0;
    QString uuid; ///< radio-browser's, empty for a station added by its address
    QString name;
    QString url;
    QString homepage;
    QString favicon;
    QString tags;
    QString country;
    QString countryCode;
    QString language;
    QString codec;
    int bitrate = 0;
    QString picture;  ///< a picture file the user chose, empty for the station's own
    bool own = false; ///< added by the user (by address or from a file)
    int edited = 0;   ///< EditedField flags
    int loudness = 0; ///< percent louder (+) or quieter (-) than the other stations, -100 to 100
    QDateTime addedAt;

    // When it is a favourite (from favourites()).
    bool favourite = false;
    qint64 folderId = 0; ///< 0: in no folder
    bool pinned = false;
    int position = 0;

    /// The library's copy of a directory station.
    [[nodiscard]] static LibraryStation fromCatalogue(const catalogue::Station& station);
    /// As a catalogue Station, for the code that shows and plays stations.
    [[nodiscard]] catalogue::Station toStation() const;
};

struct Folder
{
    qint64 id = 0;
    QString name;
    int position = 0;
    int stations = 0;
};

/// One listening session of a station.
struct StationPlay
{
    qint64 id = 0;
    LibraryStation station;
    QDateTime startedAt;
    int seconds = 0; ///< 0 while it still plays
};

/// A song a station named while it played.
struct SongPlay
{
    qint64 id = 0;
    qint64 stationId = 0; ///< 0 when the station is no longer kept
    QString stationName;
    QString artist;
    QString title;
    QDateTime playedAt;
};

} // namespace radiobird::services::library
