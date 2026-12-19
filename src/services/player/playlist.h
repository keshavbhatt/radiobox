#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;

namespace radiobird::services::playlist {

/// Playlist files stations hand out instead of the stream itself. HLS is a playlist too, but
/// mpv plays it directly, so it is never opened here.
enum class Kind
{
    None,
    M3u,
    Pls,
    Asx,
    Xspf,
    Hls,
};

/// Whether the player may open the address: http, https, mms, mmsh, rtsp or rtmp with a host.
/// Never a file, a descriptor or one of mpv's own kinds (lavfi://, memory://, edl://), from a
/// station's entry, a playlist, an HLS list or anywhere else.
[[nodiscard]] bool isStreamUrl(const QUrl& url);
/// What the address's file name says it is.
[[nodiscard]] Kind kindFromUrl(const QUrl& url);
/// What a downloaded file is, from its Content-Type and first bytes; None for audio.
[[nodiscard]] Kind kindFromContent(const QByteArray& head, const QString& contentType);
/// The stream addresses in a playlist file, in order, relative ones resolved against base.
/// Only http, https, mms, rtsp and rtmp addresses are kept. A file whose kind lists nothing is
/// read again as a plain list of addresses, as some servers send under any name.
[[nodiscard]] QList<QUrl> parse(const QByteArray& body, Kind kind, const QUrl& base);
/// For an HLS master playlist, the one stream to play: its audio rendition when it has one,
/// otherwise the best variant with sound only (the lightest with lightest set), otherwise the
/// lightest variant, as the pictures in the others are of no use here. Empty for a playlist
/// that is not a master (it is played as it is).
[[nodiscard]] QUrl hlsVariant(const QByteArray& body, const QUrl& base, bool lightest = false);

} // namespace radiobird::services::playlist

namespace radiobird::services {

/// Turns a playlist address (.m3u, .pls, .asx, .xspf) into the stream addresses it lists, in
/// the background. Other addresses, HLS included, come back as they are without a request,
/// unless asked to look at what the address sends (byContent): a playlist without a name.
class StreamResolver : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(StreamResolver)

public:
    explicit StreamResolver(QObject* parent = nullptr);
    ~StreamResolver() override;

    [[nodiscard]] static bool needsResolving(const QUrl& url);
    void setUserAgent(const QByteArray& userAgent) { m_userAgent = userAgent; }
    void setTimeout(int milliseconds) { m_timeoutMs = milliseconds; }

    /// Why a playlist gave no stream.
    enum class Error
    {
        /// No answer, or the connection broke.
        Network,
        /// HTTP 401, 403 or 451.
        Refused,
        /// HTTP 404 or 410.
        Gone,
        /// An answer with no stream in it: a web page, an empty playlist.
        NoStream,
    };
    Q_ENUM(Error)

    /// Answers with resolved() or failed(); a new call cancels the one before.
    void resolve(const QUrl& url, bool byContent = false);
    /// Fetches an HLS playlist and answers with variantChosen() when it is a master; nothing
    /// otherwise. Runs beside the player, which opens the master itself meanwhile.
    void inspectHls(const QUrl& url, bool lightest);
    void cancel();

Q_SIGNALS:
    void resolved(const QUrl& playlist, const QList<QUrl>& streams);
    void failed(const QUrl& playlist, const QString& reason, radiobird::services::StreamResolver::Error error);
    void variantChosen(const QUrl& master, const QUrl& variant);
    /// What the address sent is HLS (just before resolved() with the address itself).
    void hlsFound(const QUrl& url);

private:
    void finish(QNetworkReply* reply);
    void finishHls(QNetworkReply* reply);
    [[nodiscard]] QNetworkReply* get(const QUrl& url);

    QNetworkAccessManager* m_network = nullptr;
    QPointer<QNetworkReply> m_reply;
    bool m_lightest = false;
    QByteArray m_userAgent;
    int m_timeoutMs = 8000;
};

} // namespace radiobird::services
