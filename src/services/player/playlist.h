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

/// What the address's file name says it is.
[[nodiscard]] Kind kindFromUrl(const QUrl& url);
/// What a downloaded file is, from its Content-Type and first bytes; None for audio.
[[nodiscard]] Kind kindFromContent(const QByteArray& head, const QString& contentType);
/// The stream addresses in a playlist file, in order, relative ones resolved against base.
/// Only http, https, mms, rtsp and rtmp addresses are kept.
[[nodiscard]] QList<QUrl> parse(const QByteArray& body, Kind kind, const QUrl& base);

} // namespace radiobird::services::playlist

namespace radiobird::services {

/// Turns a playlist address (.m3u, .pls, .asx, .xspf) into the stream addresses it lists, in
/// the background. Other addresses, HLS included, come back as they are without a request.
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

    /// Answers with resolved() or failed(); a new call cancels the one before.
    void resolve(const QUrl& url);
    void cancel();

Q_SIGNALS:
    void resolved(const QUrl& playlist, const QList<QUrl>& streams);
    void failed(const QUrl& playlist, const QString& reason);

private:
    void finish(QNetworkReply* reply);

    QNetworkAccessManager* m_network = nullptr;
    QPointer<QNetworkReply> m_reply;
    QByteArray m_userAgent;
    int m_timeoutMs = 8000;
};

} // namespace radiobird::services
