#include "app/adapters/address_checker.h"

#include "services/plain_request.h"
#include "services/player/playlist.h"

#include <QCoreApplication>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

using namespace Qt::StringLiterals;

namespace radiobird::app {

namespace {

constexpr int kTimeoutMs = 8000;
/// A playlist file larger than this is not one.
constexpr qint64 kMostPlaylist = 1024 * 1024;

QString header(const QNetworkReply* reply, const char* name)
{
    return QString::fromUtf8(reply->rawHeader(name)).trimmed();
}

/// "channels=2;samplerate=44100;bitrate=128" as some stations send it.
int audioInfo(const QString& info, QStringView key)
{
    for (const QString& part : info.split(u';')) {
        if (part.section(u'=', 0, 0).trimmed() == key) {
            return part.section(u'=', 1).trimmed().toInt();
        }
    }
    return 0;
}

} // namespace

AddressChecker::AddressChecker(QObject* parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
    , m_resolver(new services::StreamResolver(this))
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(kTimeoutMs);
    connect(&m_timer, &QTimer::timeout, this, [this] { finish(false); });
    connect(m_resolver, &services::StreamResolver::resolved, this,
            [this](const QUrl& /*playlist*/, const QList<QUrl>& streams) {
                if (streams.isEmpty()) {
                    finish(false);
                } else {
                    ask(streams.first());
                }
            });
    connect(m_resolver, &services::StreamResolver::failed, this, [this] { finish(false); });
}

AddressChecker::~AddressChecker()
{
    cancel();
}

QString AddressChecker::codecOf(const QString& contentType)
{
    const QString type = contentType.section(u';', 0, 0).trimmed().toLower();
    if (type == u"audio/mpeg" || type == u"audio/mp3" || type == u"audio/mpeg3") {
        return u"MP3"_s;
    }
    if (type == u"audio/aac" || type == u"audio/aacp" || type == u"audio/x-aac" || type == u"audio/mp4") {
        return u"AAC"_s;
    }
    if (type == u"audio/opus" || contentType.contains(u"opus", Qt::CaseInsensitive)) {
        return u"Opus"_s;
    }
    if (type == u"audio/ogg" || type == u"application/ogg" || type == u"audio/vorbis") {
        return u"Vorbis"_s;
    }
    if (type == u"audio/flac" || type == u"audio/x-flac") {
        return u"FLAC"_s;
    }
    if (type.startsWith(u"audio/")) {
        return type.mid(6).toUpper();
    }
    return {};
}

void AddressChecker::check(const QString& address)
{
    cancel();
    m_check = {};
    m_check.address = address;
    m_busy = true;
    QUrl url = QUrl::fromUserInput(address.trimmed());
    if (url.isLocalFile()) {
        // A playlist file dropped or typed: the stream it names.
        QFile file(url.toLocalFile());
        const QList<QUrl> streams = file.size() < kMostPlaylist && file.open(QIODevice::ReadOnly)
                                        ? services::playlist::parse(file.readAll(), services::playlist::kindFromUrl(url), url)
                                        : QList<QUrl>{};
        url = streams.value(0);
    }
    if (!url.isValid() || (url.scheme() != u"http" && url.scheme() != u"https")) {
        QTimer::singleShot(0, this, [this] { finish(false); });
        return;
    }
    m_timer.start();
    if (services::StreamResolver::needsResolving(url)) {
        m_resolver->resolve(url);
    } else {
        ask(url);
    }
}

void AddressChecker::cancel()
{
    m_busy = false;
    m_timer.stop();
    m_resolver->cancel();
    if (QNetworkReply* reply = m_reply.data(); reply != nullptr) {
        m_reply.clear();
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

void AddressChecker::ask(const QUrl& stream)
{
    QNetworkRequest request = services::plainRequest(stream);
    request.setRawHeader("Icy-MetaData", "1");
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      u"%1/%2"_s.arg(QCoreApplication::applicationName().section(u'-', 0, 0),
                                    QCoreApplication::applicationVersion()));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    m_reply = m_network->get(request);
    connect(m_reply, &QNetworkReply::metaDataChanged, this, &AddressChecker::readHeaders);
    connect(m_reply, &QNetworkReply::finished, this, [this] {
        if (m_busy) {
            readHeaders();
        }
    });
}

void AddressChecker::readHeaders()
{
    if (m_reply == nullptr || !m_busy) {
        return;
    }
    const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status >= 300 && status < 400) {
        return;
    }
    const QString type = m_reply->header(QNetworkRequest::ContentTypeHeader).toString();
    m_check.codec = codecOf(type);
    const bool hls = type.contains(u"mpegurl", Qt::CaseInsensitive);
    m_check.bitrate = header(m_reply, "icy-br").section(u',', 0, 0).toInt();
    const QString info = header(m_reply, "ice-audio-info").isEmpty() ? header(m_reply, "icy-audio-info")
                                                                      : header(m_reply, "ice-audio-info");
    m_check.channels = audioInfo(info, u"channels") > 0 ? audioInfo(info, u"channels")
                                                         : audioInfo(info, u"ice-channels");
    if (m_check.bitrate == 0) {
        m_check.bitrate = audioInfo(info, u"bitrate") > 0 ? audioInfo(info, u"bitrate")
                                                           : audioInfo(info, u"ice-bitrate");
    }
    m_check.name = header(m_reply, "icy-name");
    m_check.style = header(m_reply, "icy-genre");
    finish(status == 200 && (!m_check.codec.isEmpty() || hls));
}

void AddressChecker::finish(bool plays)
{
    if (!m_busy) {
        return;
    }
    ui::model::AddressCheck check = m_check;
    check.plays = plays;
    cancel();
    Q_EMIT checked(check);
}

} // namespace radiobird::app
