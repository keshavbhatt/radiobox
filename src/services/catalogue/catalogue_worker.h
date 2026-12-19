#pragma once

#include "core/db/trouble.h"
#include "services/catalogue/radio_browser_json.h"
#include "services/catalogue/station.h"

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QUrl>

#include <memory>

class QNetworkAccessManager;
class QTemporaryDir;

namespace radiobird::core::db {
class Connection;
}

namespace radiobird::services::catalogue {

class ApiRequest;
class CatalogueWriter;

/// The catalogue's writing side, on a thread of its own so the window never waits for it: it
/// installs the bundled list, fetches and swaps in the full list, merges live answers and keeps
/// the local marks. Its methods are called through Catalogue on its thread; it answers with
/// signals.
class CatalogueWorker : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(CatalogueWorker)

public:
    static constexpr int kBatchSize = 2000;

    explicit CatalogueWorker(QString databasePath);
    ~CatalogueWorker() override;

    void open();
    void close();
    /// Fills an empty database from the seed file (see seed_file.h); does nothing otherwise.
    void installSeed(const QString& seedPath);
    void merge(quint64 token, const radiobird::services::catalogue::StationList& stations);
    void recordFailure(const QString& uuid, const QDateTime& when);
    void recordSuccess(const QString& uuid);
    void setHidden(const QString& uuid, const QString& name, bool hidden);
    /// The whole list from the directory, streamed into staging and swapped in at the end.
    void refresh(const QList<QUrl>& servers, const QByteArray& userAgent, int timeoutMs);
    void cancelRefresh();

Q_SIGNALS:
    /// `path`: the file in use (a stand-in in a temporary folder when the user's could not be
    /// used); `trouble`: what was wrong with the user's file (core::db::Trouble).
    void opened(bool ok, const QString& path, int trouble);
    /// The most played stations of the seed are in; the rest follow (seeded()).
    void seedStarted(int stations);
    void seeded(bool ok, int stations, qint64 milliseconds);
    void merged(quint64 token, const QStringList& added, int updated);
    void hiddenChanged();
    void refreshProgress(int stations);
    /// reached: a server answered (false when offline).
    void refreshFinished(bool ok, bool reached, int stations);

private:
    void onRefreshChunk(const QByteArray& bytes);
    void onRefreshFinished(bool ok, bool unreachable);
    bool stagePending();
    bool openAt(const QString& path);

    QString m_path;
    std::unique_ptr<QTemporaryDir> m_standIn;
    std::unique_ptr<core::db::Connection> m_connection;
    std::unique_ptr<CatalogueWriter> m_writer;
    QNetworkAccessManager* m_network = nullptr;
    QPointer<ApiRequest> m_refresh;
    radio_browser::ArrayStream m_stream;
    StationList m_pending;
    bool m_refreshFailed = false;
};

} // namespace radiobird::services::catalogue
