#include "services/catalogue/api_request.h"

#include "services/catalogue/logging.h"
#include "services/plain_request.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

using namespace Qt::StringLiterals;

namespace radiobird::services::catalogue {

namespace {

constexpr int kServerError = 500;
constexpr int kClientError = 400;
constexpr int kSuccess = 200;
constexpr int kRedirect = 300;

int statusOf(const QNetworkReply* reply)
{
    return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
}

} // namespace

ApiRequest::ApiRequest(QNetworkAccessManager* network, Options options, QObject* parent)
    : QObject(parent)
    , m_network(network)
    , m_options(std::move(options))
{}

ApiRequest::~ApiRequest()
{
    dropReply(true);
}

void ApiRequest::dropReply(bool abort)
{
    QNetworkReply* reply = m_reply.data();
    m_reply.clear();
    if (reply == nullptr) {
        return;
    }
    QObject::disconnect(reply, nullptr, this, nullptr);
    if (abort) {
        reply->abort();
    }
    reply->deleteLater();
}

void ApiRequest::start()
{
    m_next = 0;
    tryNext();
}

void ApiRequest::abort()
{
    m_done = true;
    dropReply(true);
    deleteLater();
}

void ApiRequest::tryNext()
{
    dropReply(false);
    if (m_next >= m_options.servers.size()) {
        finish(false, {}, !m_reached);
        return;
    }
    QUrl url = m_options.servers.at(m_next++);
    url.setPath(url.path() + m_options.path);
    url.setQuery(m_options.query);
    QNetworkRequest request = services::plainRequest(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, m_options.userAgent);
    request.setTransferTimeout(m_options.timeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    qCDebug(lcDirectory) << "GET" << url.toString(QUrl::RemoveQuery) << m_options.query.toString();
    QNetworkReply* reply = m_network->get(request);
    m_reply = reply;
    connect(reply, &QNetworkReply::readyRead, this, &ApiRequest::onReadyRead);
    connect(reply, &QNetworkReply::finished, this, &ApiRequest::onFinished);
}

void ApiRequest::onReadyRead()
{
    QNetworkReply* reply = m_reply.data();
    if (!m_options.stream || reply == nullptr) {
        return;
    }
    const int status = statusOf(reply);
    if (status < kSuccess || status >= kRedirect) {
        return; // an error page; onFinished decides
    }
    if (!m_streaming) {
        m_streaming = true;
        Q_EMIT answering(m_options.servers.at(m_next - 1));
    }
    Q_EMIT chunk(reply->readAll());
}

void ApiRequest::onFinished()
{
    QNetworkReply* reply = m_reply.data();
    if (reply == nullptr || m_done) {
        return;
    }
    const int status = statusOf(reply);
    const QNetworkReply::NetworkError error = reply->error();
    if (status > 0) {
        m_reached = true;
    }
    if (error == QNetworkReply::NoError && status >= kSuccess && status < kRedirect) {
        if (m_options.stream) {
            onReadyRead();
            finish(true, {}, false);
            return;
        }
        const QByteArray body = reply->readAll();
        // The directory answers in JSON; a page in its place (a hotel's or a station's sign-in
        // page, a proxy's notice) is no answer, so the next server is asked.
        const QByteArray start = body.left(64).trimmed();
        if (start.startsWith('[') || start.startsWith('{')) {
            finish(true, body, false);
            return;
        }
        qCInfo(lcDirectory) << m_options.servers.at(m_next - 1).host() << "answered with something that is not JSON";
        tryNext();
        return;
    }
    const QUrl server = m_options.servers.at(m_next - 1);
    qCInfo(lcDirectory) << server.host() << "did not answer:" << status << reply->errorString();
    if (m_streaming) {
        finish(false, {}, false); // half a list is no list; the next refresh starts again
        return;
    }
    if (status >= kClientError && status < kServerError) {
        finish(false, reply->readAll(), false);
        return;
    }
    tryNext();
}

void ApiRequest::finish(bool ok, const QByteArray& body, bool unreachable)
{
    if (m_done) {
        return;
    }
    m_done = true;
    dropReply(false);
    Q_EMIT finished(ok, body, unreachable);
    deleteLater();
}

} // namespace radiobird::services::catalogue
