#include "services/player/playlist.h"

#include "services/plain_request.h"
#include "services/player/player_logging.h"

#include <QHash>
#include <QMap>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>

#include <algorithm>
#include <iterator>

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
    return playlist::isStreamUrl(url) ? url : QUrl();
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

bool playlist::isStreamUrl(const QUrl& url)
{
    static const QStringList kSchemes{u"http"_s, u"https"_s, u"mms"_s, u"mmsh"_s, u"rtsp"_s, u"rtmp"_s};
    return url.isValid() && !url.host().isEmpty() && kSchemes.contains(url.scheme().toLower());
}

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
    QList<QUrl> out;
    switch (kind) {
    case Kind::M3u:
        return parseM3u(text, base);
    case Kind::Pls:
        out = parsePls(text, base);
        break;
    case Kind::Asx: {
        static const QRegularExpression kRef(u"<(?:ref|entryref)\\s+href\\s*=\\s*[\"']([^\"']+)[\"']"_s,
                                             QRegularExpression::CaseInsensitiveOption);
        out = parseByPattern(text, base, kRef);
        break;
    }
    case Kind::Xspf: {
        static const QRegularExpression kLocation(u"<location>\\s*([^<]+?)\\s*</location>"_s,
                                                  QRegularExpression::CaseInsensitiveOption);
        out = parseByPattern(text, base, kLocation);
        break;
    }
    case Kind::Hls:
    case Kind::None:
        return {};
    }
    // Named .asx or .pls and sent as a bare list of addresses.
    if (out.isEmpty() && !text.trimmed().startsWith(u'<')) {
        out = parseM3u(text, base);
    }
    return out;
}

QUrl playlist::hlsVariant(const QByteArray& body, const QUrl& base, bool lightest)
{
    const QString text = QString::fromUtf8(body).remove(u'\r');
    if (!text.contains(u"#EXT-X-STREAM-INF"_s)) {
        return {};
    }
    static const QRegularExpression kAttribute(u"([A-Z0-9-]+)=(\"[^\"]*\"|[^,]*)"_s);
    const auto attributes = [](const QString& line) {
        QHash<QString, QString> out;
        for (QRegularExpressionMatchIterator it = kAttribute.globalMatch(line); it.hasNext();) {
            const QRegularExpressionMatch m = it.next();
            QString value = m.captured(2);
            if (value.startsWith(u'"') && value.endsWith(u'"') && value.size() >= 2) {
                value = value.mid(1, value.size() - 2);
            }
            out.insert(m.captured(1), value);
        }
        return out;
    };
    struct Variant
    {
        QUrl url;
        qint64 bandwidth = 0;
        bool soundOnly = false;
    };
    QList<Variant> variants;
    QUrl rendition;
    QUrl defaultRendition;
    const QStringList lines = text.split(u'\n');
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const QString line = lines.at(i).trimmed();
        if (line.startsWith(u"#EXT-X-MEDIA:"_s)) {
            const auto a = attributes(line.mid(13));
            if (a.value(u"TYPE"_s) == u"AUDIO"_s && !a.value(u"URI"_s).isEmpty() &&
                isStreamUrl(base.resolved(QUrl(a.value(u"URI"_s))))) {
                const QUrl url = base.resolved(QUrl(a.value(u"URI"_s)));
                if (rendition.isEmpty()) {
                    rendition = url;
                }
                if (defaultRendition.isEmpty() && a.value(u"DEFAULT"_s) == u"YES"_s) {
                    defaultRendition = url;
                }
            }
        } else if (line.startsWith(u"#EXT-X-STREAM-INF:"_s)) {
            const auto a = attributes(line.mid(18));
            qsizetype next = i + 1;
            while (next < lines.size() && (lines.at(next).trimmed().isEmpty() || lines.at(next).startsWith(u'#'))) {
                ++next;
            }
            if (next >= lines.size()) {
                break;
            }
            const QUrl url = base.resolved(QUrl(lines.at(next).trimmed()));
            if (!isStreamUrl(url)) {
                i = next;
                continue;
            }
            const QString codecs = a.value(u"CODECS"_s).toLower();
            static const QRegularExpression kPicture(u"avc|hvc|hev|vp0?[89]|av01|mp4v"_s);
            const qint64 bandwidth = a.value(u"BANDWIDTH"_s).toLongLong();
            // Without codecs named, a variant this light carries sound only.
            constexpr qint64 kSoundOnlyBandwidth = 400000;
            variants.append(Variant{.url = url,
                                    .bandwidth = bandwidth,
                                    .soundOnly = codecs.isEmpty() ? bandwidth > 0 && bandwidth <= kSoundOnlyBandwidth
                                                                  : !codecs.contains(kPicture)});
            i = next;
        }
    }
    if (!defaultRendition.isEmpty()) {
        return defaultRendition;
    }
    if (!rendition.isEmpty()) {
        return rendition;
    }
    if (variants.isEmpty()) {
        return {};
    }
    QList<Variant> sound;
    std::ranges::copy_if(variants, std::back_inserter(sound), &Variant::soundOnly);
    if (!sound.isEmpty()) {
        const auto best = lightest ? std::ranges::min_element(sound, {}, &Variant::bandwidth)
                                   : std::ranges::max_element(sound, {}, &Variant::bandwidth);
        return best->url;
    }
    return std::ranges::min_element(variants, {}, &Variant::bandwidth)->url;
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

QNetworkReply* StreamResolver::get(const QUrl& url)
{
    cancel();
    QNetworkRequest request = plainRequest(url);
    request.setTransferTimeout(m_timeoutMs);
    if (!m_userAgent.isEmpty()) {
        request.setHeader(QNetworkRequest::UserAgentHeader, m_userAgent);
    }
    QNetworkReply* reply = m_network->get(request);
    m_reply = reply;
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, url] {
        if (reply->bytesAvailable() > kMaxPlaylistBytes) {
            cancel();
            Q_EMIT failed(url, u"the playlist is too large"_s, Error::NoStream);
        }
    });
    return reply;
}

void StreamResolver::resolve(const QUrl& url, bool byContent)
{
    cancel();
    if (!byContent && !needsResolving(url)) {
        QMetaObject::invokeMethod(
            this, [this, url] { Q_EMIT resolved(url, {url}); }, Qt::QueuedConnection);
        return;
    }
    QNetworkReply* reply = get(url);
    // An address named like a playlist that turns out to be the stream itself plays as it is.
    connect(reply, &QNetworkReply::metaDataChanged, this, [this, reply, url] {
        const QString type = reply->header(QNetworkRequest::ContentTypeHeader).toString().toLower();
        if (type.startsWith(u"audio/") && !type.contains(u"mpegurl") && !type.contains(u"scpls")) {
            qCDebug(lcPlayer) << "playlist address is a stream:" << url << type;
            cancel();
            Q_EMIT resolved(url, {url});
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply] { finish(reply); });
}

void StreamResolver::inspectHls(const QUrl& url, bool lightest)
{
    m_lightest = lightest;
    QNetworkReply* reply = get(url);
    connect(reply, &QNetworkReply::finished, this, [this, reply] { finishHls(reply); });
}

void StreamResolver::finishHls(QNetworkReply* reply)
{
    if (reply != m_reply) {
        return;
    }
    m_reply.clear();
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
        return;
    }
    const QUrl variant = playlist::hlsVariant(reply->readAll(), reply->url(), m_lightest);
    if (!variant.isEmpty()) {
        qCDebug(lcPlayer) << "HLS master" << reply->request().url() << "plays" << variant;
        Q_EMIT variantChosen(reply->request().url(), variant);
    }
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
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const Error error = status == 401 || status == 403 || status == 451 ? Error::Refused
                            : status == 404 || status == 410               ? Error::Gone
                                                                           : Error::Network;
        Q_EMIT failed(url, reply->errorString(), error);
        return;
    }
    const QByteArray body = reply->readAll();
    const QString type = reply->header(QNetworkRequest::ContentTypeHeader).toString();
    playlist::Kind kind = playlist::kindFromContent(body, type);
    if (kind == playlist::Kind::None) {
        kind = playlist::kindFromUrl(url);
    }
    if (kind == playlist::Kind::Hls) {
        Q_EMIT hlsFound(url);
        Q_EMIT resolved(url, {url});
        return;
    }
    if (kind == playlist::Kind::None) {
        Q_EMIT failed(url, type.contains(u"html"_s) ? u"the address gives a web page"_s : u"the address gives no sound"_s,
                      Error::NoStream);
        return;
    }
    const QList<QUrl> streams = playlist::parse(body, kind, reply->url());
    if (streams.isEmpty()) {
        Q_EMIT failed(url, u"the playlist lists no stream"_s, Error::NoStream);
        return;
    }
    qCDebug(lcPlayer) << "playlist" << url << "lists" << streams;
    Q_EMIT resolved(url, streams);
}

} // namespace radiobird::services
