#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QUrlQuery>

class QNetworkAccessManager;
class QNetworkReply;

namespace radiobird::services::catalogue {

/// One GET to radio-browser's API, tried on each server in turn until one answers: a server
/// that cannot be reached, times out or fails (HTTP 5xx) hands over to the next. A 4xx answer is
/// final. Deletes itself after finished().
class ApiRequest : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(ApiRequest)

public:
    struct Options
    {
        QList<QUrl> servers; ///< base addresses, in the order to try them
        QString path;        ///< e.g. "/json/stations/search"
        QUrlQuery query;
        QByteArray userAgent;
        int timeoutMs = 10000; ///< without a byte arriving
        bool stream = false;   ///< hand the body over in chunk() as it arrives
    };

    ApiRequest(QNetworkAccessManager* network, Options options, QObject* parent = nullptr);
    ~ApiRequest() override;

    void start();
    /// Stops without finished().
    void abort();

Q_SIGNALS:
    /// The first bytes from a server that answered (stream mode).
    void answering(const QUrl& server);
    void chunk(const QByteArray& bytes);
    /// ok: a server answered with 2xx and the whole body arrived (in `body`, or in chunks).
    /// unreachable: no server could be reached at all (offline, or every server down).
    void finished(bool ok, const QByteArray& body, bool unreachable);

private:
    void tryNext();
    void onReadyRead();
    void onFinished();
    void finish(bool ok, const QByteArray& body, bool unreachable);
    void dropReply(bool abort);

    QNetworkAccessManager* m_network;
    Options m_options;
    QPointer<QNetworkReply> m_reply;
    qsizetype m_next = 0;
    bool m_streaming = false;
    bool m_reached = false;
    bool m_done = false;
};

} // namespace radiobird::services::catalogue
