#pragma once

#include "services/library/library_types.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>

namespace radiobox::core::db {
class Connection;
}

namespace radiobox::services::library {

/// The station history (what played, when, for how long) and the song history (each song a
/// station named), in the library's database. Owned by Library.
class History : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(History)

public:
    /// A song named again within this many minutes on the same station is the same play.
    static constexpr int kSameSongMinutes = 15;

    explicit History(const core::db::Connection& connection, QObject* parent = nullptr);

    /// A station started playing (its library id, from Library::remember()); returns the entry
    /// to finish with stoppedPlaying().
    qint64 startedPlaying(qint64 stationId, const QDateTime& when = QDateTime::currentDateTimeUtc());
    void stoppedPlaying(qint64 entry, const QDateTime& when = QDateTime::currentDateTimeUtc());
    /// Newest first; `search` matches the station's name, country and tags.
    [[nodiscard]] QList<StationPlay> stations(const QString& search = {}, const QDateTime& since = {},
                                              int limit = 500, int offset = 0) const;
    /// When each play stations() finds began, newest first, in seconds since 1970 (UTC): all of
    /// them, for a view that groups them by day before it reads them a page at a time.
    [[nodiscard]] QList<qint64> stationTimes(const QString& search = {}, const QDateTime& since = {}) const;
    [[nodiscard]] QList<LibraryStation> recentStations(int limit) const;
    /// How many stations played since `since`, each counted once.
    [[nodiscard]] int stationCount(const QDateTime& since = {}) const;
    bool clearStations();

    /// Adds a song unless it is the one the station named last (a repeated title).
    qint64 addSong(qint64 stationId, const QString& stationName, const QString& artist, const QString& title,
                   const QDateTime& when = QDateTime::currentDateTimeUtc());
    /// Newest first; every word of `search` must be in the artist, title or station name, case
    /// and accents ignored; with `stationId` (a library id), only that station's songs.
    [[nodiscard]] QList<SongPlay> songs(const QString& search = {}, const QDateTime& since = {},
                                        int limit = 500, int offset = 0, qint64 stationId = 0) const;
    [[nodiscard]] int songCount(const QString& search = {}, const QDateTime& since = {},
                                qint64 stationId = 0) const;
    /// When each song songs() finds was played, newest first, in seconds since 1970 (UTC).
    [[nodiscard]] QList<qint64> songTimes(const QString& search = {}, const QDateTime& since = {},
                                          qint64 stationId = 0) const;
    bool clearSongs();
    /// "Keep songs for": forgets songs played before `before`.
    int forgetSongsBefore(const QDateTime& before);

    /// Rows for the full backup and its restore.
    [[nodiscard]] QList<SongPlay> allSongs() const;

Q_SIGNALS:
    void stationsChanged();
    void songsChanged();

private:
    const core::db::Connection& m_connection;
};

} // namespace radiobox::services::library
