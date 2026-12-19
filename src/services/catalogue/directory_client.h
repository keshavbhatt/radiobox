#pragma once

#include "services/catalogue/catalogue_reader.h"
#include "services/catalogue/station.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QUrlQuery>

#include <functional>

class QNetworkAccessManager;

namespace radiobox::services::catalogue {

class ApiRequest;

/// radio-browser.info's API, without blocking: the servers are found by DNS (the SRV record
/// _api._tcp.radio-browser.info, else the round-robin name all.api.radio-browser.info), tried in
/// random order, the next one when one fails. Every request names the app in its User-Agent.
class DirectoryClient : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(DirectoryClient)

public:
    /// Whether the directory answers: Offline when no server could be reached last time.
    enum class Reach
    {
        Unknown,
        Online,
        Offline,
    };
    Q_ENUM(Reach)

    using Id = quint64;

    explicit DirectoryClient(QObject* parent = nullptr);
    ~DirectoryClient() override;

    /// "Radiobox/<version>" by default, from the application's name and version.
    void setUserAgent(const QByteArray& userAgent) { m_userAgent = userAgent; }
    [[nodiscard]] QByteArray userAgent() const { return m_userAgent; }
    /// Fixed servers instead of a DNS lookup (tests, or a server the user chose).
    void setServers(const QList<QUrl>& servers);
    [[nodiscard]] QList<QUrl> servers() const { return m_servers; }
    /// Without a byte arriving, a server counts as failed after this long.
    void setTimeout(int milliseconds) { m_timeoutMs = milliseconds; }
    [[nodiscard]] Reach reach() const { return m_reach; }
    [[nodiscard]] QNetworkAccessManager* network() const { return m_network; }

    /// The directory's own search, for the same query as the local one: the name, and the
    /// filters. Answers with stationsReceived() or failed().
    Id search(const StationQuery& query, int limit = 100);
    /// The current listing of stations (before playing one: its address may have changed).
    Id stationsByUuid(const QStringList& uuids);
    /// Counts a play of the station, as radio-browser asks of every client, and answers with
    /// its current stream address (clickReported()). Once per play.
    Id reportClick(const QString& uuid);
    Id vote(const QString& uuid);
    /// Forgets a request: no signal comes for it.
    void cancel(Id id);

    /// Calls back with the servers to use, after a DNS lookup when none is known yet.
    void withServers(const std::function<void(const QList<QUrl>&)>& callback);
    /// Records how the last request went, for reach(): a refresh made elsewhere reports here.
    void noteReach(bool reached);

Q_SIGNALS:
    void reachChanged(radiobox::services::catalogue::DirectoryClient::Reach reach);
    void stationsReceived(radiobox::services::catalogue::DirectoryClient::Id id,
                          const radiobox::services::catalogue::StationList& stations);
    void clickReported(radiobox::services::catalogue::DirectoryClient::Id id, const QString& uuid,
                       const QUrl& stream);
    /// `answered`: the directory answered at all; `ok`: it counted the vote.
    void voted(radiobox::services::catalogue::DirectoryClient::Id id, const QString& uuid, bool ok, bool answered);
    void failed(radiobox::services::catalogue::DirectoryClient::Id id);

private:
    using Handler = std::function<void(bool ok, const QByteArray& body)>;
    Id get(const QString& path, const QUrlQuery& query, const Handler& handler);
    void discover();
    void discovered(const QList<QUrl>& servers);

    QNetworkAccessManager* m_network;
    QByteArray m_userAgent;
    QList<QUrl> m_servers;
    bool m_fixedServers = false;
    bool m_discovering = false;
    QElapsedTimer m_sinceDiscovery;
    QList<std::function<void(const QList<QUrl>&)>> m_waiting;
    QHash<Id, QPointer<ApiRequest>> m_requests;
    QList<Id> m_cancelled;
    Id m_lastId = 0;
    int m_timeoutMs = 10000;
    Reach m_reach = Reach::Unknown;
};

} // namespace radiobox::services::catalogue
