#include "services/catalogue/catalogue_worker.h"

#include "core/db/connection.h"
#include "services/catalogue/api_request.h"
#include "services/catalogue/catalogue_reader.h"
#include "services/catalogue/catalogue_schema.h"
#include "services/catalogue/catalogue_writer.h"
#include "services/catalogue/logging.h"
#include "services/catalogue/seed_file.h"

#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QUrlQuery>

using namespace Qt::StringLiterals;

namespace radiobird::services::catalogue {

CatalogueWorker::CatalogueWorker(QString databasePath)
    : m_path(std::move(databasePath))
{}

CatalogueWorker::~CatalogueWorker()
{
    close();
}

bool CatalogueWorker::openAt(const QString& path)
{
    m_writer.reset();
    m_connection = std::make_unique<core::db::Connection>();
    if (!schema::open(*m_connection, path)) {
        m_connection.reset();
        return false;
    }
    m_writer = std::make_unique<CatalogueWriter>(*m_connection);
    return true;
}

void CatalogueWorker::open()
{
    using core::db::Trouble;
    if (openAt(m_path)) {
        Q_EMIT opened(true, m_path, static_cast<int>(Trouble::None));
        return;
    }
    // The list is a copy of the directory's, made again from the bundled one; what the user
    // marked in it (hidden stations) stays in the file set aside.
    Trouble trouble = core::db::diagnose(m_path, schema::kVersion);
    if (trouble == Trouble::None) {
        trouble = Trouble::Damaged;
    }
    qCWarning(lcCatalogue) << "the station list cannot be opened at" << m_path << "trouble"
                           << static_cast<int>(trouble);
    if (trouble == Trouble::Damaged || trouble == Trouble::Newer) {
        const QString kept = core::db::setAside(m_path, trouble == Trouble::Damaged ? u"damaged" : u"newer");
        if (!kept.isEmpty() && openAt(m_path)) {
            Q_EMIT opened(true, m_path, static_cast<int>(trouble));
            return;
        }
    }
    // Locked by another program, or in a folder that cannot be written: a list of this
    // session's own, in a temporary folder.
    m_standIn = std::make_unique<QTemporaryDir>();
    if (m_standIn->isValid() && openAt(m_standIn->filePath(u"catalogue.sqlite"_s))) {
        m_path = m_standIn->filePath(u"catalogue.sqlite"_s);
        qCWarning(lcCatalogue) << "this session's station list is at" << m_path;
        Q_EMIT opened(true, m_path, static_cast<int>(trouble));
        return;
    }
    Q_EMIT opened(false, m_path, static_cast<int>(trouble));
}

void CatalogueWorker::close()
{
    cancelRefresh();
    m_writer.reset();
    m_connection.reset();
}

void CatalogueWorker::installSeed(const QString& seedPath)
{
    if (!m_writer) {
        Q_EMIT seeded(false, 0, 0);
        return;
    }
    const CatalogueReader reader(*m_connection);
    if (reader.stationCount() > 0 || seedPath.isEmpty()) {
        Q_EMIT seeded(false, reader.stationCount(), 0);
        return;
    }
    QElapsedTimer timer;
    timer.start();
    seed::Info info;
    // The most played stations go in first, on their own, so Home has stations to show at
    // once; then the whole list replaces them.
    bool first = true;
    bool ok = m_writer->beginStage() &&
              seed::read(
                  seedPath, kBatchSize,
                  [this, &first, &info](const StationList& batch) {
                      if (first) {
                          first = false;
                          const QDateTime fetched =
                              QDateTime::fromSecsSinceEpoch(info.fetchedAt, QTimeZone::UTC);
                          if (!m_writer->stage(batch) || !m_writer->commitStage(u"seed"_s, fetched) ||
                              !m_writer->beginStage()) {
                              return false;
                          }
                          Q_EMIT seedStarted(m_writer->stagedCount());
                      }
                      return m_writer->stage(batch);
                  },
                  &info);
    const int staged = m_writer->stagedCount();
    ok =
        ok && m_writer->commitStage(u"seed"_s, QDateTime::fromSecsSinceEpoch(info.fetchedAt, QTimeZone::UTC));
    if (ok) {
        qCInfo(lcCatalogue) << "bundled list installed:" << staged << "stations in" << timer.elapsed() << "ms";
    } else {
        m_writer->abortStage();
        qCInfo(lcCatalogue) << "no bundled list installed: the list comes with the first refresh";
    }
    Q_EMIT seeded(ok, ok ? staged : 0, timer.elapsed());
}

void CatalogueWorker::merge(quint64 token, const StationList& stations)
{
    if (!m_writer) {
        Q_EMIT merged(token, {}, 0);
        return;
    }
    const CatalogueWriter::MergeResult result = m_writer->merge(stations);
    Q_EMIT merged(token, result.added, result.updated);
}

void CatalogueWorker::recordFailure(const QString& uuid, const QDateTime& when)
{
    if (m_writer) {
        m_writer->recordFailure(uuid, when);
    }
}

void CatalogueWorker::recordSuccess(const QString& uuid)
{
    if (m_writer) {
        m_writer->recordSuccess(uuid);
    }
}

void CatalogueWorker::setHidden(const QString& uuid, const QString& name, bool hidden)
{
    if (m_writer && m_writer->setHidden(uuid, name, hidden, QDateTime::currentDateTimeUtc())) {
        Q_EMIT hiddenChanged();
    }
}

void CatalogueWorker::refresh(const QList<QUrl>& servers, const QByteArray& userAgent, int timeoutMs)
{
    if (!m_writer || m_refresh) {
        return;
    }
    if (m_network == nullptr) {
        m_network = new QNetworkAccessManager(this);
    }
    m_stream = {};
    m_pending.clear();
    m_refreshFailed = !m_writer->beginStage();
    QUrlQuery query;
    query.addQueryItem(u"hidebroken"_s, u"true"_s);
    // The server's default limit is far below the size of the list.
    query.addQueryItem(u"limit"_s, u"1000000"_s);
    m_refresh = new ApiRequest(m_network,
                               ApiRequest::Options{.servers = servers,
                                                   .path = u"/json/stations"_s,
                                                   .query = query,
                                                   .userAgent = userAgent,
                                                   .timeoutMs = timeoutMs,
                                                   .stream = true},
                               this);
    connect(m_refresh, &ApiRequest::chunk, this, &CatalogueWorker::onRefreshChunk);
    connect(m_refresh, &ApiRequest::finished, this,
            [this](bool ok, const QByteArray&, bool unreachable) { onRefreshFinished(ok, unreachable); });
    qCInfo(lcCatalogue) << "refreshing the station list";
    m_refresh->start();
}

void CatalogueWorker::cancelRefresh()
{
    if (m_refresh) {
        m_refresh->abort();
        m_refresh.clear();
        if (m_writer) {
            m_writer->abortStage();
        }
        Q_EMIT refreshFinished(false, true, 0);
    }
}

bool CatalogueWorker::stagePending()
{
    if (m_pending.isEmpty()) {
        return true;
    }
    const bool ok = m_writer->stage(m_pending);
    m_pending.clear();
    Q_EMIT refreshProgress(m_writer->stagedCount());
    return ok;
}

void CatalogueWorker::onRefreshChunk(const QByteArray& bytes)
{
    if (m_refreshFailed) {
        return;
    }
    m_stream.feed(bytes);
    const QList<QByteArray> objects = m_stream.takeObjects();
    for (const QByteArray& object : objects) {
        Station s = radio_browser::stationFromJson(QJsonDocument::fromJson(object).object());
        if (s.isValid()) {
            m_pending.append(std::move(s));
        }
    }
    if (m_stream.hasError() || (m_pending.size() >= kBatchSize && !stagePending())) {
        qCWarning(lcCatalogue) << "the station list did not read; the saved list stays";
        m_refreshFailed = true;
    }
}

void CatalogueWorker::onRefreshFinished(bool ok, bool unreachable)
{
    m_refresh.clear();
    // A list much shorter than the one in place is a broken answer, not a shrunk directory.
    const CatalogueReader reader(*m_connection);
    const int before = reader.stationCount();
    ok = ok && !m_refreshFailed && m_stream.isFinished() && stagePending();
    const int staged = m_writer->stagedCount();
    if (ok && staged < before / 2) {
        qCWarning(lcCatalogue) << "the directory sent" << staged << "stations where" << before
                               << "were known; the saved list stays";
        ok = false;
    }
    ok = ok && m_writer->commitStage(u"refresh"_s, QDateTime::currentDateTimeUtc());
    if (!ok) {
        m_writer->abortStage();
    }
    m_pending.clear();
    m_stream = {};
    Q_EMIT refreshFinished(ok, !unreachable, ok ? staged : 0);
}

} // namespace radiobird::services::catalogue
