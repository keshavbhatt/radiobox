#pragma once

#include "services/player/song_title.h"
#include "services/player/station.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QMetaType>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

namespace radiobird::services {

/// The cover of a song (P5): MusicBrainz names the release group of the recording, the Cover
/// Art Archive serves its front cover. Asking costs one MusicBrainz request a second at most,
/// as its rules ask, and every request names the app in its User-Agent. Answers are kept, so a
/// song heard again (or recorded after it was shown) is not looked up twice.
///
/// Without an artist nothing is looked up: a title alone finds the wrong song too often.
class SongArtwork : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(SongArtwork)

public:
    /// A recording must match this well (MusicBrainz's score, 0 to 100) to be believed.
    static constexpr int kMinScore = 90;
    /// Covers kept in memory.
    static constexpr int kKept = 64;
    /// The cache folder at most, and how long a saved cover stays in it.
    static constexpr qint64 kCacheBytes = 20LL * 1024 * 1024;
    static constexpr int kCacheDays = 60;

    struct Art
    {
        SongInfo song;
        /// The picture: a local file when a cache folder is set, else the archive's address.
        /// Empty when the song has no known cover.
        QUrl url;
        QByteArray image;
        /// image/jpeg or image/png.
        QByteArray mimeType;
        /// How MusicBrainz knew the song: as sent, or only with its first two parts the other
        /// way round (songtitle::titleFirst()); None when it did not, or the answer was known.
        TitleOrder::Match match = TitleOrder::Match::None;

        [[nodiscard]] bool isNull() const { return image.isEmpty(); }
    };

    /// With no network given, it makes its own.
    explicit SongArtwork(QNetworkAccessManager* network = nullptr, QObject* parent = nullptr);
    ~SongArtwork() override;

    /// MusicBrainz asks for a name, a version and a way to reach the maker.
    void setUserAgent(const QByteArray& userAgent) { m_userAgent = userAgent; }
    /// Other servers, for tests.
    void setServers(const QUrl& musicBrainz, const QUrl& coverArt);
    /// Where covers are saved, so their url is a local file (the desktop's media controls
    /// want one). Empty: nothing is saved. The folder is trimmed to kCacheBytes and kCacheDays
    /// now, on another thread.
    void setCacheFolder(const QString& folder);

    /// Looks the song up (and, when nothing is found, with its first two parts the other way
    /// round, as stations that send the title first mean it); found() follows, also for a song with no cover (then with a null
    /// Art). A song already known is answered at once from memory (still through found(),
    /// after this returns).
    void lookUp(const radiobird::services::SongInfo& song);
    /// Forgets the songs waiting and drops the question on its way: nothing more is sent until
    /// the next lookUp() (song covers turned off).
    void cancelAll();
    /// The answer already known for a song, if any.
    [[nodiscard]] const Art* known(const SongInfo& song) const;

    /// The key songs are known by: artist and title, case and spaces ignored.
    [[nodiscard]] static QString keyOf(const SongInfo& song);
    /// MusicBrainz's search for a song.
    [[nodiscard]] static QString queryFor(const SongInfo& song);
    /// Release groups worth trying for a MusicBrainz answer, best first: of the first
    /// recording scoring kMinScore or more, official albums and singles before compilations,
    /// live records and the rest. At most `limit`.
    [[nodiscard]] static QStringList releaseGroups(const QByteArray& json, int limit = 3);

Q_SIGNALS:
    void found(const radiobird::services::SongArtwork::Art& art);

private:
    struct Job
    {
        SongInfo song;
        QString key;
        QStringList groups;
        /// Asked title first, after nothing was found as sent.
        bool titleFirst = false;
        TitleOrder::Match match = TitleOrder::Match::None;
    };

    void next();
    void askMusicBrainz();
    void onMusicBrainz(QNetworkReply* reply);
    void askCoverArt();
    void onCoverArt(QNetworkReply* reply);
    void finish(Art art, bool remember);
    QNetworkReply* get(const QUrl& url);

    QNetworkAccessManager* m_network;
    QByteArray m_userAgent;
    QUrl m_musicBrainz;
    QUrl m_coverArt;
    QString m_folder;

    QList<Job> m_queue;
    bool m_busy = false;
    Job m_job;
    QPointer<QNetworkReply> m_reply;
    QElapsedTimer m_lastMusicBrainz;
    QTimer m_wait;

    QHash<QString, Art> m_known;
    QList<QString> m_order;
};

} // namespace radiobird::services

Q_DECLARE_METATYPE(radiobird::services::SongArtwork::Art)
