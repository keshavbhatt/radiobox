#pragma once

// A stand-in for a radio-browser server on 127.0.0.1, for the directory client's tests: it
// answers each request with what the test's handler returns, and remembers what it was asked.

#include <QHash>
#include <QList>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

#include <functional>

namespace testdata {

struct FakeRequest
{
    QString path;
    QUrlQuery query;
    QByteArray userAgent;
    /// The Accept-Language header as sent; "(none)" when there was none.
    QByteArray acceptLanguage = "(none)";
};

struct FakeReply
{
    int status = 200;
    QByteArray body;
    int delayMs = 0;          ///< answer after this long
    bool cutShort = false;    ///< promise the whole body, send half, then hang up
    bool neverAnswer = false; ///< keep the connection open and silent
};

// No Q_OBJECT: it has no signals, and a header of the tests is not run through moc.
class FakeDirectory : public QObject
{
public:
    using Handler = std::function<FakeReply(const FakeRequest&)>;

    explicit FakeDirectory(Handler handler, QObject* parent = nullptr)
        : QObject(parent)
        , m_handler(std::move(handler))
    {
        m_server.listen(QHostAddress::LocalHost);
        connect(&m_server, &QTcpServer::newConnection, this, &FakeDirectory::accept);
    }

    [[nodiscard]] QUrl url() const
    {
        return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort()));
    }
    [[nodiscard]] const QList<FakeRequest>& requests() const { return m_requests; }
    void setHandler(Handler handler) { m_handler = std::move(handler); }

    /// An address where nothing listens, for a server that is down.
    static QUrl deadUrl()
    {
        QTcpServer probe;
        probe.listen(QHostAddress::LocalHost);
        const quint16 port = probe.serverPort();
        probe.close();
        return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(port));
    }

private:
    void accept()
    {
        while (QTcpSocket* socket = m_server.nextPendingConnection()) {
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] { read(socket); });
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        }
    }

    void read(QTcpSocket* socket)
    {
        QByteArray& buffer = m_buffers[socket];
        buffer += socket->readAll();
        const qsizetype end = buffer.indexOf("\r\n\r\n");
        if (end < 0) {
            return;
        }
        const QList<QByteArray> lines = buffer.left(end).split('\n');
        m_buffers.remove(socket);
        FakeRequest request;
        const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
        const QUrl target(QString::fromLatin1(first.value(1)));
        request.path = target.path();
        request.query = QUrlQuery(target);
        for (const QByteArray& line : lines) {
            if (line.toLower().startsWith("user-agent:")) {
                request.userAgent = line.mid(11).trimmed();
            } else if (line.toLower().startsWith("accept-language:")) {
                request.acceptLanguage = line.mid(16).trimmed();
            }
        }
        m_requests.append(request);
        const FakeReply reply = m_handler(request);
        if (reply.neverAnswer) {
            return;
        }
        QTimer::singleShot(reply.delayMs, socket, [socket, reply] { answer(socket, reply); });
    }

    static void answer(QTcpSocket* socket, const FakeReply& reply)
    {
        QByteArray head = "HTTP/1.1 " + QByteArray::number(reply.status) + " Fake\r\n";
        head += "Content-Type: application/json\r\nConnection: close\r\n";
        head += "Content-Length: " + QByteArray::number(reply.body.size()) + "\r\n\r\n";
        socket->write(head);
        socket->write(reply.cutShort ? reply.body.left(reply.body.size() / 2) : reply.body);
        socket->flush();
        socket->disconnectFromHost();
    }

    Handler m_handler;
    QTcpServer m_server;
    QHash<QTcpSocket*, QByteArray> m_buffers;
    QList<FakeRequest> m_requests;
};

} // namespace testdata
