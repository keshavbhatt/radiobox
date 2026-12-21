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

namespace radiobox::services {

/// The cover of a song (P5): MusicBrainz names the release group of the recording, the Cover
/// Art Archive serves its front cover. When it has none, the iTunes search and then Deezer's
/// are asked, and their answer believed only when its artist and title are the song's (owner,
/// 2026-12-20: more sources for covers). Asking costs one MusicBrainz request a second at most,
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
        /// Where the cover came from, as the listener is told: "MusicBrainz", "iTunes" or
        /// "Deezer". Empty without a cover.
        QString source;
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
    /// Other servers, for tests. An empty iTunes or Deezer address leaves that one out.
    void setServers(const QUrl& musicBrainz, const QUrl& coverArt, const QUrl& iTunes = {}, const QUrl& deezer = {});
    /// Where covers are saved, so their url is a local file (the desktop's media controls
    /// want one). Empty: nothing is saved. The folder is trimmed to kCacheBytes and kCacheDays
    /// now, on another thread.
    void setCacheFolder(const QString& folder);

    /// Looks the song up (and, when nothing is found, with its first two parts the other way
    /// round, as stations that send the title first mean it); found() follows, also for a song with no cover (then with a null
    /// Art). A song already known is answered at once from memory (still through found(),
    /// after this returns).
    void lookUp(const radiobox::services::SongInfo& song);
    /// Forgets the songs waiting and drops the question on its way: nothing more is sent until
    /// the next lookUp() (song covers turned off).
    void cancelAll();
    /// The answer already known for a song, if any.
    [[nodiscard]] const Art* known(const SongInfo& song) const;

    /// The cover saved for a song in `folder` by an earlier look-up, or empty.
    [[nodiscard]] static QString savedCover(const QString& folder, const SongInfo& song);
    /// The key songs are known by: artist and title, case and spaces ignored.
    [[nodiscard]] static QString keyOf(const SongInfo& song);
    /// MusicBrainz's search for a song.
    [[nodiscard]] static QString queryFor(const SongInfo& song);
    /// Release groups worth trying for a MusicBrainz answer, best first: of the first
    /// recording scoring kMinScore or more, official albums and singles before compilations,
    /// live records and the rest. At most `limit`.
    [[nodiscard]] static QStringList releaseGroups(const QByteArray& json, int limit = 3);
    /// Whether a search's answer names the song: artist and title alike once case, accents,
    /// punctuation, "feat." and words in brackets are set aside; a title may go on after the
    /// song's ("Get Lucky Radio Edit").
    [[nodiscard]] static bool sameSong(const SongInfo& song, const QString& artist, const QString& title);
    /// The cover in an iTunes search's answer (made 500 px) for the first result that is the
    /// song, or empty.
    [[nodiscard]] static QUrl iTunesCover(const QByteArray& json, const SongInfo& song);
    /// The same in a Deezer search's answer.
    [[nodiscard]] static QUrl deezerCover(const QByteArray& json, const SongInfo& song);

Q_SIGNALS:
    void found(const radiobox::services::SongArtwork::Art& art);

private:
    enum class Source : quint8 { ITunes, Deezer };

    struct Job
    {
        SongInfo song;
        QString key;
        QStringList groups;
        /// Asked title first, after nothing was found as sent.
        bool titleFirst = false;
        /// Asked without the words naming a version (a remix, an edit), after nothing was found
        /// with them: the song's own cover (owner, 2026-12-21).
        bool plain = false;
        TitleOrder::Match match = TitleOrder::Match::None;
        /// The other searches still to ask, and whether any server failed to answer (then
        /// "no cover" is not remembered).
        QList<Source> others;
        bool failed = false;
    };

    void next();
    /// The song as this round of the search asks for it: as sent, or without its version words.
    [[nodiscard]] SongInfo searched() const;
    void askMusicBrainz();
    void onMusicBrainz(QNetworkReply* reply);
    void askCoverArt();
    void onCoverArt(QNetworkReply* reply);
    void askOthers();
    void askNextOther();
    void onOther(QNetworkReply* reply, Source source);
    void onOtherImage(QNetworkReply* reply, Source source);
    /// Saved, remembered and told.
    void deliver(const QByteArray& data, const QByteArray& type, const QUrl& from, const QString& source);
    [[nodiscard]] bool trusted(const QUrl& image) const;
    void finish(Art art, bool remember);
    QNetworkReply* get(const QUrl& url);

    QNetworkAccessManager* m_network;
    QByteArray m_userAgent;
    QUrl m_musicBrainz;
    QUrl m_coverArt;
    QUrl m_iTunes;
    QUrl m_deezer;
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

} // namespace radiobox::services

Q_DECLARE_METATYPE(radiobox::services::SongArtwork::Art)
