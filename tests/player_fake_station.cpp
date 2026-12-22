#include "player_fake_station.h"

#include <QFile>

#include <algorithm>

using namespace Qt::StringLiterals;

QByteArray playerTestFile(const QString& name)
{
    QFile file(QStringLiteral(RADIOBOX_PLAYER_TEST_DATA) + u'/' + name);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

FakeStation::FakeStation(QObject* parent)
    : QObject(parent)
{
    connect(&m_server, &QTcpServer::newConnection, this, &FakeStation::onConnection);
    m_pump.setInterval(20);
    connect(&m_pump, &QTimer::timeout, this, &FakeStation::pump);
}

FakeStation::~FakeStation()
{
    dropAll();
}

bool FakeStation::listen()
{
    return m_server.listen(QHostAddress::LocalHost);
}

QUrl FakeStation::url(const QString& path) const
{
    return QUrl(u"http://127.0.0.1:"_s + QString::number(m_server.serverPort()) + path);
}

void FakeStation::setAudio(const QByteArray& data, const QByteArray& contentType, int bytesPerSecond)
{
    m_audio = data;
    m_type = contentType;
    m_rate = bytesPerSecond;
}

void FakeStation::servePlaylist(const QString& path, const QByteArray& body, const QByteArray& contentType)
{
    m_playlists.insert(path, {body, contentType});
}

int FakeStation::listeners() const
{
    return int(std::ranges::count_if(m_clients, [](const Client& client) { return client.streaming; }));
}

void FakeStation::onConnection()
{
    while (QTcpSocket* socket = m_server.nextPendingConnection()) {
        if (m_refuse) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        Client client;
        client.socket = socket;
        m_clients.insert(socket, client);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { onRequest(socket); });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            m_clients.remove(socket);
            socket->deleteLater();
        });
    }
}

void FakeStation::onRequest(QTcpSocket* socket)
{
    auto it = m_clients.find(socket);
    if (it == m_clients.end() || it->streaming) {
        socket->readAll();
        return;
    }
    it->request += socket->readAll();
    if (!it->request.contains("\r\n\r\n")) {
        return;
    }
    ++m_requests;
    const QList<QByteArray> words = it->request.left(it->request.indexOf("\r\n")).split(' ');
    const QString path = QString::fromLatin1(words.value(1));
    if (m_playlists.contains(path)) {
        const auto& [body, type] = m_playlists.value(path);
        if (type == "gone") {
            socket->write("HTTP/1.0 404 Not Found\r\nContent-Length: 0\r\n\r\n");
            socket->disconnectFromHost();
            return;
        }
        if (type == "redirect") {
            socket->write("HTTP/1.0 302 Found\r\nLocation: " + body + "\r\nContent-Length: 0\r\n\r\n");
            socket->disconnectFromHost();
            return;
        }
        socket->write("HTTP/1.0 200 OK\r\nContent-Type: " + type + "\r\nContent-Length: " +
                      QByteArray::number(body.size()) + "\r\n\r\n" + body);
        socket->disconnectFromHost();
        return;
    }
    if (m_status != 0) {
        socket->write("HTTP/1.0 " + QByteArray::number(m_status) + " No\r\nContent-Length: 0\r\n\r\n");
        socket->disconnectFromHost();
        return;
    }
    ++m_connections;
    it->meta = it->request.toLower().contains("icy-metadata: 1");
    it->streaming = true;
    it->untilMeta = m_metaInterval;
    it->since.start();
    QByteArray head = "HTTP/1.0 200 OK\r\nContent-Type: " + m_type + "\r\nicy-name: " + m_name +
                      "\r\nicy-br: " + QByteArray::number(m_rate * 8 / 1000) + "\r\n";
    if (it->meta) {
        head += "icy-metaint: " + QByteArray::number(m_metaInterval) + "\r\n";
    }
    socket->write(head + "\r\n");
    if (!m_pump.isActive()) {
        m_pump.start();
    }
    pump();
}

void FakeStation::pump()
{
    for (Client& client : m_clients) {
        if (!client.streaming || !client.socket || m_silent || m_audio.isEmpty()) {
            continue;
        }
        const double seconds = double(client.since.elapsed()) / 1000.0 + m_burstSeconds;
        const auto due = qint64(seconds * m_rate);
        if (due > client.sent) {
            sendAudio(client, due - client.sent);
        }
    }
}

void FakeStation::sendAudio(Client& client, qint64 bytes)
{
    QByteArray out;
    while (bytes > 0) {
        qint64 take = std::min<qint64>(bytes, m_audio.size() - client.position);
        if (client.meta) {
            take = std::min<qint64>(take, client.untilMeta);
        }
        out += m_audio.mid(client.position, take);
        client.position = (client.position + take) % m_audio.size();
        client.sent += take;
        bytes -= take;
        if (client.meta) {
            client.untilMeta -= int(take);
            if (client.untilMeta == 0) {
                client.untilMeta = m_metaInterval;
                const bool titled = ++client.metaBlocks > m_titleDelay && !m_title.isEmpty();
                QByteArray text = titled ? "StreamTitle='" + m_title + "';" : QByteArray();
                const auto blocks = int((text.size() + 15) / 16);
                text.resize(qsizetype(blocks) * 16, '\0');
                out += char(blocks) + text;
            }
        }
    }
    client.socket->write(out);
}

void FakeStation::dropAll()
{
    const QList<QTcpSocket*> sockets = m_clients.keys();
    m_clients.clear();
    for (QTcpSocket* socket : sockets) {
        socket->disconnect(this);
        socket->abort();
        socket->deleteLater();
    }
}
