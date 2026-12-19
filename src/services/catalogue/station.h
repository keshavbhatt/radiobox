#pragma once

#include <QList>
#include <QMetaType>
#include <QString>

namespace radiobird::services::catalogue {

/// A station of the directory as the app keeps it: radio-browser's fields that the screens and
/// the player use, plus what the app adds locally.
struct Station
{
    QString uuid; ///< radio-browser's stationuuid: the station's identity
    QString name;
    QString url;         ///< the address as listed (may be a playlist)
    QString urlResolved; ///< the stream behind it, as radio-browser last saw it
    QString homepage;
    QString favicon;
    QString tags; ///< comma separated, as listed
    QString country;
    QString countryCode; ///< ISO 3166-1 alpha-2, upper case
    QString state;
    QString language; ///< comma separated names, as listed
    QString languageCodes;
    QString codec;   ///< upper case: MP3, AAC, AAC+, OGG, FLAC, ...
    int bitrate = 0; ///< kbps, 0 when unknown
    bool hls = false;
    int votes = 0;
    int clickCount = 0; ///< plays in the last day, as counted by radio-browser
    int clickTrend = 0;
    qint64 lastChange = 0; ///< seconds since the epoch, UTC
    double geoLat = 0.0;
    double geoLong = 0.0;
    bool hasGeo = false;

    // Local facts, filled by the store's reads.
    int otherStreams = 0;      ///< other listings merged into this one (see alternatives())
    bool notAnswering = false; ///< failed to play repeatedly lately, here

    /// The address to hand the player when nothing newer is known.
    [[nodiscard]] QString playUrl() const { return urlResolved.isEmpty() ? url : urlResolved; }
    [[nodiscard]] bool isValid() const { return !uuid.isEmpty() && !url.isEmpty(); }
};

using StationList = QList<Station>;

} // namespace radiobird::services::catalogue

Q_DECLARE_METATYPE(radiobird::services::catalogue::Station)
