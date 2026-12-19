#include "services/player/playlist.h"

#include "services/player/player_logging.h"

#include <QMap>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>

using namespace Qt::StringLiterals;

namespace radiobird::services {

namespace {

constexpr qint64 kMaxPlaylistBytes = 512 * 1024;

QUrl streamUrl(QString text, const QUrl& base)
{
    text = text.trimmed();
    if (text.isEmpty()) {
        return {};
    }
    QUrl url = base.resolved(QUrl(text));
    if (url.scheme() == u"icy") {
        url.setScheme(u"http"_s);
    }
    static const QStringList kSchemes{u"http"_s, u"https"_s, u"mms"_s, u"mmsh"_s, u"rtsp"_s, u"rtmp"_s};
    return url.isValid() && kSchemes.contains(url.scheme().toLower()) ? url : QUrl();
}

QList<QUrl> parseM3u(const QString& text, const QUrl& base)
{
    QList<QUrl> out;
    for (const QStringView line : QStringView(text).split(u'\n')) {
        const QStringView trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(u'#')) {
            continue;
        }
        if (const QUrl url = streamUrl(trimmed.toString(), base); url.isValid()) {
            out.append(url);
        }
    }
    return out;
}

QList<QUrl> parsePls(const QString& text, const QUrl& base)
{
    static const QRegularExpression kEntry(u"^\\s*File(\\d+)\\s*=\\s*(.+?)\\s*$"_s,
                                           QRegularExpression::CaseInsensitiveOption |
                                               QRegularExpression::MultilineOption);
    QMap<int, QUrl> byNumber;
    QRegularExpressionMatchIterator it = kEntry.globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch match = it.next();
        if (const QUrl url = streamUrl(match.captured(2), base); url.isValid()) {
            byNumber.insert(match.captured(1).toInt(), url);
        }
    }
    return byNumber.values();
}

QList<QUrl> parseByPattern(const QString& text, const QUrl& base, const QRegularExpression& pattern)
{
    QList<QUrl> out;
    QRegularExpressionMatchIterator it = pattern.globalMatch(text);
    while (it.hasNext()) {
        QString value = it.next().captured(1);
        value.replace(u"&amp;"_s, u"&"_s);
        if (const QUrl url = streamUrl(value, base); url.isValid()) {
            out.append(url);
        }
    }
    return out;
}

} // namespace

playlist::Kind playlist::kindFromUrl(const QUrl& url)
{
    const QString path = url.path().toLower();
    if (path.endsWith(u".m3u8")) {
        return Kind::Hls;
    }
    if (path.endsWith(u".m3u")) {
        return Kind::M3u;
    }
    if (path.endsWith(u".pls")) {
        return Kind::Pls;
    }
    if (path.endsWith(u".asx") || path.endsWith(u".wax") || path.endsWith(u".wvx")) {
        return Kind::Asx;
    }
    if (path.endsWith(u".xspf")) {
        return Kind::Xspf;
    }
    return Kind::None;
}

playlist::Kind playlist::kindFromContent(const QByteArray& head, const QString& contentType)
{
    const QByteArray start = head.left(4096).trimmed().toLower();
    if (start.startsWith("#extm3u") && start.contains("#ext-x-")) {
        return Kind::Hls;
    }
    if (start.startsWith("[playlist]")) {
        return Kind::Pls;
    }
    if (start.startsWith("<asx")) {
        return Kind::Asx;
    }
    if (start.contains("<playlist") && start.contains("xspf")) {
        return Kind::Xspf;
    }
    const QString type = contentType.toLower();
    if (start.startsWith("#extm3u") || type.contains(u"mpegurl")) {
        return Kind::M3u;
    }
    if (type.contains(u"scpls")) {
        return Kind::Pls;
    }
    // A plain list of addresses, as some servers send with a text type.
    if (type.startsWith(u"text/") && (start.startsWith("http://") || start.startsWith("https://"))) {
        return Kind::M3u;
    }
    return Kind::None;
}

QList<QUrl> playlist::parse(const QByteArray& body, Kind kind, const QUrl& base)
{
    QString text = QString::fromUtf8(body);
    text.remove(u'\r');
    switch (kind) {
    case Kind::M3u:
        return parseM3u(text, base);
    case Kind::Pls:
        return parsePls(text, base);
    case Kind::Asx: {
        static const QRegularExpression kRef(u"<(?:ref|entryref)\\s+href\\s*=\\s*[\"']([^\"']+)[\"']"_s,
                                             QRegularExpression::CaseInsensitiveOption);
        return parseByPattern(text, base, kRef);
    }
    case Kind::Xspf: {
        static const QRegularExpression kLocation(u"<location>\\s*([^<]+?)\\s*</location>"_s,
                                                  QRegularExpression::CaseInsensitiveOption);
        return parseByPattern(text, base, kLocation);
    }
    case Kind::Hls:
    case Kind::None:
        break;
    }
    return {};
}

StreamResolver::StreamResolver(QObject* parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{}

StreamResolver::~StreamResolver()
{
    cancel();
}

bool StreamResolver::needsResolving(const QUrl& url)
{
    const playlist::Kind kind = playlist::kindFromUrl(url);
    return kind != playlist::Kind::None && kind != playlist::Kind::Hls;
}

void StreamResolver::cancel()
{
    QNetworkReply* reply = m_reply.data();
    m_reply.clear();
    if (reply != nullptr) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

void StreamResolver::resolve(const QUrl& url)
{
    cancel();
    if (!needsResolving(url)) {
        QMetaObject::invokeMethod(
            this, [this, url] { Q_EMIT resolved(url, {url}); }, Qt::QueuedConnection);
        return;
    }
    QNetworkRequest request(url);
    request.setTransferTimeout(m_timeoutMs);
    if (!m_userAgent.isEmpty()) {
        request.setHeader(QNetworkRequest::UserAgentHeader, m_userAgent);
    }
    QNetworkReply* reply = m_network->get(request);
    m_reply = reply;
    // An address named like a playlist that turns out to be the stream itself plays as it is.
    connect(reply, &QNetworkReply::metaDataChanged, this, [this, reply, url] {
        const QString type = reply->header(QNetworkRequest::ContentTypeHeader).toString().toLower();
        if (type.startsWith(u"audio/") && !type.contains(u"mpegurl") && !type.contains(u"scpls")) {
            qCDebug(lcPlayer) << "playlist address is a stream:" << url << type;
            cancel();
            Q_EMIT resolved(url, {url});
        }
    });
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, url] {
        if (reply->bytesAvailable() > kMaxPlaylistBytes) {
            cancel();
            Q_EMIT failed(url, u"the playlist is too large"_s);
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] { finish(reply); });
}

void StreamResolver::finish(QNetworkReply* reply)
{
    if (reply != m_reply) {
        return;
    }
    m_reply.clear();
    reply->deleteLater();
    const QUrl url = reply->request().url();
    if (reply->error() != QNetworkReply::NoError) {
        Q_EMIT failed(url, reply->errorString());
        return;
    }
    const QByteArray body = reply->readAll();
    const QString type = reply->header(QNetworkRequest::ContentTypeHeader).toString();
    playlist::Kind kind = playlist::kindFromContent(body, type);
    if (kind == playlist::Kind::None) {
        kind = playlist::kindFromUrl(url);
    }
    if (kind == playlist::Kind::Hls) {
        Q_EMIT resolved(url, {url});
        return;
    }
    const QList<QUrl> streams = playlist::parse(body, kind, reply->url());
    if (streams.isEmpty()) {
        Q_EMIT failed(url, u"the playlist lists no stream"_s);
        return;
    }
    qCDebug(lcPlayer) << "playlist" << url << "lists" << streams;
    Q_EMIT resolved(url, streams);
}

} // namespace radiobird::services
