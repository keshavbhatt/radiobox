#pragma once

#include <QList>
#include <QMetaType>
#include <QString>
#include <QUrl>

#include <cmath>

namespace radiobird::services {

/// One address a station can be heard at. Codec and bitrate are what the catalogue says, used
/// to order the streams; the player reports what it really finds in StreamFacts.
struct StationStream
{
    QUrl url;
    QString codec;
    int bitrateKbps = 0;

    friend bool operator==(const StationStream&, const StationStream&) = default;
};

/// What the player needs of a station. The catalogue and the library fill it; the player keeps
/// no link to them and reports back through signals keyed by id.
struct Station
{
    QString id;
    QString name;
    /// In the order to try; the first is the usual one.
    QList<StationStream> streams;
    /// The listener's own volume for this station, in dB added to the volume (P9).
    double volumeOffsetDb = 0.0;
    /// How loud this station was measured last time (LUFS), so levelling starts at the right
    /// gain at once; NaN when unknown. See Player::loudnessMeasured().
    double loudnessLufs = std::nan("");

    [[nodiscard]] bool isValid() const { return !streams.isEmpty(); }
    /// A station from a bare address, for the command line and "Add station".
    [[nodiscard]] static Station fromUrl(const QUrl& url, const QString& name = {})
    {
        Station station;
        station.id = url.toString();
        station.name = name.isEmpty() ? url.host() : name;
        station.streams.append(StationStream{.url = url, .codec = {}, .bitrateKbps = 0});
        return station;
    }
};

/// The song a station says it is playing, cleaned.
struct SongInfo
{
    QString artist;
    QString title;
    /// The text as the station sent it, decoded.
    QString raw;

    [[nodiscard]] bool isEmpty() const { return title.isEmpty() && artist.isEmpty(); }
    /// "Artist - Title", or the title alone.
    [[nodiscard]] QString display() const
    {
        if (artist.isEmpty()) {
            return title;
        }
        if (title.isEmpty()) {
            return artist;
        }
        return artist + QStringLiteral(" - ") + title;
    }
    friend bool operator==(const SongInfo& a, const SongInfo& b)
    {
        return a.artist == b.artist && a.title == b.title;
    }
};

/// What the info line shows: "AAC · 192 kbps · 44.1 kHz stereo".
struct StreamFacts
{
    /// Short codec name in capitals: MP3, AAC, HE-AAC, OPUS, VORBIS, FLAC.
    QString codec;
    /// The station's stated bitrate when it gives one, otherwise the measured one.
    int bitrateKbps = 0;
    int sampleRateHz = 0;
    int channels = 0;

    friend bool operator==(const StreamFacts&, const StreamFacts&) = default;
};

} // namespace radiobird::services

Q_DECLARE_METATYPE(radiobird::services::Station)
Q_DECLARE_METATYPE(radiobird::services::SongInfo)
Q_DECLARE_METATYPE(radiobird::services::StreamFacts)
