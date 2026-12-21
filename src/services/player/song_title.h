#pragma once

#include "services/player/station.h"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QVariantMap>

#include <functional>

namespace radiobox::services::songtitle {

/// Stream metadata bytes to text. UTF-8 when the bytes are valid UTF-8; otherwise Shift-JIS
/// when they read as Japanese (where Qt reads Shift-JIS), Windows-1251 when they read as
/// Cyrillic words, else Windows-1252 (a superset of Latin-1 for what stations send). UTF-8
/// that was decoded once too often on the way ("BeyoncÃ©") is repaired.
[[nodiscard]] QString decode(const QByteArray& bytes);

/// The song in a station's title text: "Artist - Title" split at the first dash with spaces
/// round it, quotes and extra spaces removed. Empty (with raw set) when the text is no song:
/// nothing, the station's own name, an address, an advert or jingle marker, "Unknown".
[[nodiscard]] SongInfo parse(const QString& text, const QString& stationName);

/// The song in mpv's metadata map (values as undecoded bytes): separate artist and title tags
/// when the stream has them (Ogg, HLS), otherwise the ICY title.
[[nodiscard]] SongInfo fromMetadata(const QVariantMap& metadata, const QString& stationName);

/// True for text that names no song (see parse()).
[[nodiscard]] bool isFiller(const QString& text, const QString& stationName);

/// The song as a station that sends "Title - Artist" or "Title - Artist - Album" means it, from
/// what parse() read as "Artist - Title": the first part is the title, the next the artist, and
/// anything after it (the album) goes.
[[nodiscard]] SongInfo titleFirst(const SongInfo& song);

/// `title` without the words that name a version of the song, which cover searches often find
/// nothing for: a part in brackets that says remix, rmx, edit, mix, version, remastered, live and
/// the like, or such a part after a dash ("Take A Moment (Morph rmx)", "Song - Radio Edit": the
/// song's own name). Brackets that are part of the name ("Hey (I Miss You)") stay. The same
/// title when there is nothing to take away, or when nothing would be left.
[[nodiscard]] QString withoutVersion(const QString& title);

} // namespace radiobox::services::songtitle

namespace radiobox::services {

/// Learns, per station, whether it sends the title before the artist: from songs the music
/// catalogue knows only with the first two parts the other way round. A few such songs, and
/// clearly more of them than songs it knows as sent, and the station's titles are read title
/// first from then on.
class TitleOrder
{
public:
    /// How the catalogue knew a song of the station.
    enum class Match : quint8 { None, AsSent, TitleFirst };
    /// Songs known title first before the order is believed.
    static constexpr int kSongs = 2;

    void heard(Match match);
    [[nodiscard]] bool isTitleFirst() const;
    void reset();

private:
    int m_asSent = 0;
    int m_titleFirst = 0;
};

/// Catches what a station repeats between songs: a slogan or an advert sent as the title. A
/// text seen several times in the last hour, each time for less than a minute, is filler from
/// then on. Time comes from the given clock (milliseconds), so tests need not wait.
class RepeatedTitleFilter
{
public:
    using Clock = std::function<qint64()>;

    explicit RepeatedTitleFilter(Clock clock = {});

    /// Tell it the station now sends this text. True when the text is known filler.
    bool isFiller(const QString& text);
    void reset();

private:
    struct Airing
    {
        qint64 at = 0;
        qint64 lasted = 0;
    };

    Clock m_clock;
    QString m_current;
    qint64 m_currentSince = 0;
    QHash<QString, QList<Airing>> m_short;
};

} // namespace radiobox::services
