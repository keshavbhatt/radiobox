#include "services/catalogue/directory_client.h"

#include "services/catalogue/api_request.h"
#include "services/catalogue/logging.h"
#include "services/catalogue/radio_browser_json.h"

#include <QCoreApplication>
#include <QDnsLookup>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QRandomGenerator>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace radiobox::services::catalogue {

namespace {

constexpr QStringView kSrvName = u"_api._tcp.radio-browser.info";
constexpr QStringView kRoundRobinHost = u"all.api.radio-browser.info";
// A failed lookup is tried again after this long, not on every request.
constexpr qint64 kRediscoverAfterMs = 10LL * 60 * 1000;

QString orderOf(Sort sort)
{
    switch (sort) {
    case Sort::Votes:
        return u"votes"_s;
    case Sort::Name:
        return u"name"_s;
    case Sort::Bitrate:
        return u"bitrate"_s;
    case Sort::RecentlyChanged:
        return u"changetimestamp"_s;
    case Sort::Trending:
        return u"clicktrend"_s;
    case Sort::Relevance:
    case Sort::Popular:
        break;
    }
    return u"clickcount"_s;
}

} // namespace

DirectoryClient::DirectoryClient(QObject* parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
    , m_userAgent((QCoreApplication::applicationName().section(u'-', 0, 0) + u'/' +
                   QCoreApplication::applicationVersion())
                      .toUtf8())
{
    if (!m_userAgent.isEmpty()) {
        m_userAgent[0] = static_cast<char>(QChar::toUpper(static_cast<char32_t>(m_userAgent[0])));
    }
}

DirectoryClient::~DirectoryClient() = default;

void DirectoryClient::setServers(const QList<QUrl>& servers)
{
    m_servers = servers;
    m_fixedServers = !servers.isEmpty();
}

void DirectoryClient::withServers(const std::function<void(const QList<QUrl>&)>& callback)
{
    const bool stale = !m_fixedServers && m_reach == Reach::Offline && m_sinceDiscovery.isValid() &&
                       m_sinceDiscovery.elapsed() > kRediscoverAfterMs;
    if (!m_servers.isEmpty() && !stale) {
        QList<QUrl> order = m_servers;
        if (!m_fixedServers) {
            std::shuffle(order.begin(), order.end(), *QRandomGenerator::global());
        }
        callback(order);
        return;
    }
    m_waiting.append(callback);
    discover();
}

void DirectoryClient::discover()
{
    if (m_discovering) {
        return;
    }
    m_discovering = true;
    auto* lookup = new QDnsLookup(QDnsLookup::SRV, kSrvName.toString(), this);
    connect(lookup, &QDnsLookup::finished, this, [this, lookup] {
        QList<QUrl> found;
        if (lookup->error() == QDnsLookup::NoError) {
            for (const QDnsServiceRecord& record : lookup->serviceRecords()) {
                QString host = record.target();
                if (host.endsWith(u'.')) {
                    host.chop(1);
                }
                QUrl url;
                url.setScheme(u"https"_s);
                url.setHost(host);
                if (record.port() != 443) {
                    url.setPort(record.port());
                }
                if (!found.contains(url)) {
                    found.append(url);
                }
            }
        } else {
            qCInfo(lcDirectory) << "no SRV record for the directory:" << lookup->errorString();
        }
        lookup->deleteLater();
        discovered(found);
    });
    lookup->lookup();
}

void DirectoryClient::discovered(const QList<QUrl>& servers)
{
    m_discovering = false;
    m_sinceDiscovery.start();
    m_servers = servers;
    // The round-robin name is the last resort: it reaches one of the servers too.
    QUrl fallback;
    fallback.setScheme(u"https"_s);
    fallback.setHost(kRoundRobinHost.toString());
    if (!m_servers.contains(fallback)) {
        m_servers.append(fallback);
    }
    qCInfo(lcDirectory) << "directory servers:" << m_servers;
    const auto waiting = std::exchange(m_waiting, {});
    for (const auto& callback : waiting) {
        withServers(callback);
    }
}

void DirectoryClient::noteReach(bool reached)
{
    const Reach now = reached ? Reach::Online : Reach::Offline;
    if (now != m_reach) {
        m_reach = now;
        Q_EMIT reachChanged(now);
    }
}

DirectoryClient::Id DirectoryClient::get(const QString& path, const QUrlQuery& query, const Handler& handler)
{
    const Id id = ++m_lastId;
    withServers([this, id, path, query, handler](const QList<QUrl>& servers) {
        if (m_cancelled.removeOne(id)) {
            return;
        }
        auto* request = new ApiRequest(m_network,
                                       ApiRequest::Options{.servers = servers,
                                                           .path = path,
                                                           .query = query,
                                                           .userAgent = m_userAgent,
                                                           .timeoutMs = m_timeoutMs,
                                                           .stream = false},
                                       this);
        m_requests.insert(id, request);
        connect(request, &ApiRequest::finished, this,
                [this, id, handler](bool ok, const QByteArray& body, bool unreachable) {
                    m_requests.remove(id);
                    noteReach(!unreachable);
                    handler(ok, body);
                });
        request->start();
    });
    return id;
}

void DirectoryClient::cancel(Id id)
{
    if (const QPointer<ApiRequest> request = m_requests.take(id); request) {
        request->abort();
    } else if (id > 0 && id <= m_lastId) {
        m_cancelled.append(id); // still waiting for the servers
    }
}

DirectoryClient::Id DirectoryClient::search(const StationQuery& query, int limit)
{
    QUrlQuery q;
    if (!query.text.trimmed().isEmpty()) {
        q.addQueryItem(u"name"_s, query.text.trimmed());
    }
    if (!query.countryCode.isEmpty()) {
        q.addQueryItem(u"countrycode"_s, query.countryCode);
    }
    if (!query.language.isEmpty()) {
        q.addQueryItem(u"language"_s, query.language);
    }
    if (!query.tag.isEmpty()) {
        q.addQueryItem(u"tag"_s, query.tag);
    }
    if (!query.codec.isEmpty()) {
        q.addQueryItem(u"codec"_s, query.codec);
    }
    if (query.minBitrate > 0) {
        q.addQueryItem(u"bitrateMin"_s, QString::number(query.minBitrate));
    }
    q.addQueryItem(u"order"_s, orderOf(query.sort));
    q.addQueryItem(u"reverse"_s, query.sort == Sort::Name ? u"false"_s : u"true"_s);
    q.addQueryItem(u"hidebroken"_s, u"true"_s);
    q.addQueryItem(u"limit"_s, QString::number(limit));
    auto* self = this;
    const Id id = m_lastId + 1;
    return get(u"/json/stations/search"_s, q, [self, id](bool ok, const QByteArray& body) {
        if (ok) {
            Q_EMIT self->stationsReceived(id, radio_browser::stationsFromJson(body));
        } else {
            Q_EMIT self->failed(id);
        }
    });
}

DirectoryClient::Id DirectoryClient::stationsByUuid(const QStringList& uuids)
{
    QUrlQuery q;
    q.addQueryItem(u"uuids"_s, uuids.join(u','));
    auto* self = this;
    const Id id = m_lastId + 1;
    return get(u"/json/stations/byuuid"_s, q, [self, id](bool ok, const QByteArray& body) {
        if (ok) {
            Q_EMIT self->stationsReceived(id, radio_browser::stationsFromJson(body));
        } else {
            Q_EMIT self->failed(id);
        }
    });
}

DirectoryClient::Id DirectoryClient::reportClick(const QString& uuid)
{
    auto* self = this;
    const Id id = m_lastId + 1;
    return get(u"/json/url/"_s + uuid, {}, [self, id, uuid](bool ok, const QByteArray& body) {
        const QJsonObject answer = QJsonDocument::fromJson(body).object();
        const QUrl stream(answer.value(u"url"_s).toString());
        if (ok && stream.isValid() && !stream.isEmpty()) {
            Q_EMIT self->clickReported(id, uuid, stream);
        } else {
            Q_EMIT self->failed(id);
        }
    });
}

DirectoryClient::Id DirectoryClient::vote(const QString& uuid)
{
    auto* self = this;
    const Id id = m_lastId + 1;
    return get(u"/json/vote/"_s + uuid, {}, [self, id, uuid](bool ok, const QByteArray& body) {
        const QJsonValue answer = QJsonDocument::fromJson(body).object().value(u"ok"_s);
        // The answer's "ok" is a bool, or the string "true" in older servers.
        const bool counted = ok && (answer.toBool() || answer.toString() == u"true"_s);
        Q_EMIT self->voted(id, uuid, counted, ok);
    });
}

} // namespace radiobox::services::catalogue
