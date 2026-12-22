#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

/// A radio station on 127.0.0.1 for the player tests: an Icecast-like HTTP server that sends
/// a short audio file over and over at its real rate, with ICY titles when asked for them. A
/// test can change the title, drop every listener, refuse new ones, answer 404, or serve a
/// playlist file at a path.
class FakeStation : public QObject
{
    Q_OBJECT

public:
    explicit FakeStation(QObject* parent = nullptr);
    ~FakeStation() override;

    bool listen();
    [[nodiscard]] QUrl url(const QString& path = QStringLiteral("/stream")) const;

    /// The sound to loop, its Content-Type and its rate in bytes per second.
    void setAudio(const QByteArray& data, const QByteArray& contentType, int bytesPerSecond);
    /// Sent before the steady rate starts, as real servers do (seconds of audio).
    void setBurstSeconds(double seconds) { m_burstSeconds = seconds; }
    void setMetaInterval(int bytes) { m_metaInterval = bytes; }
    /// The raw bytes of StreamTitle from the next metadata block on; empty sends no title.
    void setTitle(const QByteArray& title) { m_title = title; }
    /// Each listener's first `blocks` metadata blocks carry no title, as when a listener joins
    /// and the title comes only later.
    void setTitleDelay(int blocks) { m_titleDelay = blocks; }
    void setStationName(const QByteArray& name) { m_name = name; }
    /// New listeners are cut off at once.
    void setRefusing(bool refuse) { m_refuse = refuse; }
    /// New listeners get 404.
    void setNotFound(bool notFound) { m_status = notFound ? 404 : 0; }
    /// New listeners get this HTTP status and no sound (0: the stream as usual).
    void setStatus(int status) { m_status = status; }
    /// Listeners are accepted but get no sound at all.
    void setSilent(bool silent) { m_silent = silent; }
    /// Serves `body` at `path`; with the type "redirect", `body` is where `path` moved to, and
    /// with "gone" it answers 404.
    void servePlaylist(const QString& path, const QByteArray& body, const QByteArray& contentType);

    /// Cuts every listener now.
    void dropAll();
    [[nodiscard]] int connections() const { return m_connections; }
    /// Requests for the stream's path or any other, answered or not.
    [[nodiscard]] int requests() const { return m_requests; }
    [[nodiscard]] int listeners() const;

private:
    struct Client
    {
        QPointer<QTcpSocket> socket;
        QByteArray request;
        bool streaming = false;
        bool meta = false;
        qint64 sent = 0;
        qint64 position = 0;
        int untilMeta = 0;
        int metaBlocks = 0;
        QElapsedTimer since;
    };

    void onConnection();
    void onRequest(QTcpSocket* socket);
    void pump();
    void sendAudio(Client& client, qint64 bytes);

    QTcpServer m_server;
    QTimer m_pump;
    QHash<QTcpSocket*, Client> m_clients;
    QHash<QString, QPair<QByteArray, QByteArray>> m_playlists;
    QByteArray m_audio;
    QByteArray m_type = "audio/mpeg";
    int m_rate = 4000;
    double m_burstSeconds = 1.0;
    int m_metaInterval = 4000;
    QByteArray m_title;
    int m_titleDelay = 0;
    QByteArray m_name = "Test FM";
    bool m_refuse = false;
    int m_status = 0;
    int m_requests = 0;
    bool m_silent = false;
    int m_connections = 0;
};

/// The checked-in test sound files (tests/data/player).
QByteArray playerTestFile(const QString& name);
