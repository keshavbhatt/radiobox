#pragma once

#include "services/library/library_types.h"

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>

namespace radiobird::core::db {
class Connection;
}

namespace radiobird::services::library {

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
                                              int limit = 500) const;
    [[nodiscard]] QList<LibraryStation> recentStations(int limit) const;
    bool clearStations();

    /// Adds a song unless it is the one the station named last (a repeated title).
    qint64 addSong(qint64 stationId, const QString& stationName, const QString& artist, const QString& title,
                   const QDateTime& when = QDateTime::currentDateTimeUtc());
    /// Newest first; every word of `search` must be in the artist, title or station name, case
    /// and accents ignored.
    [[nodiscard]] QList<SongPlay> songs(const QString& search = {}, const QDateTime& since = {},
                                        int limit = 500, int offset = 0) const;
    [[nodiscard]] int songCount(const QString& search = {}, const QDateTime& since = {}) const;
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

} // namespace radiobird::services::library
