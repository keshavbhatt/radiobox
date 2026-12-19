#include "services/catalogue/catalogue.h"

#include "core/app_paths.h"
#include "core/db/connection.h"
#include "core/db/trouble.h"
#include "services/catalogue/catalogue_schema.h"
#include "services/catalogue/catalogue_worker.h"
#include "services/catalogue/logging.h"
#include "services/catalogue/seed_file.h"

#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>
#include <QThread>
#include <QTimeZone>

#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;

namespace radiobox::services::catalogue {

namespace {

constexpr int kRefreshCheckMs = 60 * 60 * 1000;
constexpr int kFirstRefreshCheckMs = 60 * 1000;
constexpr int kRefreshTimeoutMs = 60 * 1000;
// The whole list with its search index takes about 70 MB, and as much again while it is written.
constexpr qint64 kRoomForTheList = qint64{150} * 1024 * 1024;

} // namespace

Catalogue::Catalogue(QObject* parent)
    : QObject(parent)
    , m_directory(new DirectoryClient(this))
{
    m_livePause.setSingleShot(true);
    m_livePause.setInterval(kLivePauseMs);
    connect(&m_livePause, &QTimer::timeout, this, &Catalogue::startLiveSearch);
    m_refreshCheck.setInterval(kRefreshCheckMs);
    connect(&m_refreshCheck, &QTimer::timeout, this, &Catalogue::refreshIfDue);
    connect(m_directory, &DirectoryClient::stationsReceived, this, &Catalogue::onStationsReceived);
    connect(m_directory, &DirectoryClient::failed, this, &Catalogue::onFailed);
    connect(m_directory, &DirectoryClient::reachChanged, this, &Catalogue::reachChanged);
    connect(m_directory, &DirectoryClient::clickReported, this,
            [this](DirectoryClient::Id id, const QString& uuid, const QUrl& stream) {
                finishResolve(id, uuid, stream, true);
            });
    connect(m_directory, &DirectoryClient::voted, this,
            [this](DirectoryClient::Id, const QString& uuid, bool ok, bool answered) {
                Q_EMIT voted(uuid, ok, answered);
            });
}

Catalogue::~Catalogue()
{
    stop();
}

template <typename Function>
void Catalogue::onWorker(Function&& function)
{
    if (m_worker != nullptr) {
        QMetaObject::invokeMethod(m_worker, std::forward<Function>(function), Qt::QueuedConnection);
    }
}

void Catalogue::start(const QString& databasePath, const QString& seedPath)
{
    if (m_thread != nullptr) {
        return;
    }
    m_databasePath =
        databasePath.isEmpty() ? QDir(core::paths::dataDir()).filePath(u"catalogue.sqlite"_s) : databasePath;
    m_seedPath = seedPath.isEmpty() ? seed::bundledPath() : seedPath;
    QDir().mkpath(QFileInfo(m_databasePath).absolutePath());

    m_thread = new QThread(this);
    m_thread->setObjectName(u"catalogue"_s);
    m_worker = new CatalogueWorker(m_databasePath);
    m_worker->moveToThread(m_thread);
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &CatalogueWorker::opened, this, &Catalogue::onOpened);
    connect(m_worker, &CatalogueWorker::seeded, this, [this](bool ok, int stations, qint64 ms) {
        const bool wasSettingUp = std::exchange(m_settingUp, false);
        if (!ok && wasSettingUp) {
            // What is in stays; the views stop saying more is coming.
            Q_EMIT stationsChanged();
        }
        if (ok) {
            qCInfo(lcCatalogue) << "the bundled list of" << stations << "stations is in, after" << ms << "ms";
            Q_EMIT stationsChanged();
        } else if (ms > 0 && QStorageInfo(QFileInfo(m_databasePath).absolutePath()).bytesAvailable() < kRoomForTheList) {
            // Tried and stopped by a full disk: the few stations of the first part stay.
            qCWarning(lcCatalogue) << "the disk has no room for the station list";
            Q_EMIT trouble(static_cast<int>(core::db::Trouble::Unwritable));
        }
        m_refreshCheck.start();
        QTimer::singleShot(kFirstRefreshCheckMs, this, &Catalogue::refreshIfDue);
    });
    connect(m_worker, &CatalogueWorker::seedStarted, this, [this](int stations) {
        qCInfo(lcCatalogue) << "the first" << stations << "stations of the bundled list are in";
        m_settingUp = true;
        Q_EMIT stationsChanged();
    });
    connect(m_worker, &CatalogueWorker::merged, this, [this](quint64 token, const QStringList& added, int) {
        const QString text = m_liveTexts.take(token);
        Q_EMIT liveSearchFinished(text, added);
    });
    connect(m_worker, &CatalogueWorker::hiddenChanged, this, &Catalogue::hiddenChanged);
    connect(m_worker, &CatalogueWorker::refreshProgress, this, &Catalogue::refreshProgress);
    connect(m_worker, &CatalogueWorker::refreshFinished, this, [this](bool ok, bool reached, int stations) {
        m_refreshing = false;
        m_directory->noteReach(reached);
        qCInfo(lcCatalogue) << "refresh" << (ok ? "done:" : "failed:") << stations << "stations";
        Q_EMIT refreshFinished(ok);
        if (ok) {
            Q_EMIT stationsChanged();
        }
    });
    m_thread->start();
    onWorker([worker = m_worker] { worker->open(); });
}

void Catalogue::onOpened(bool ok, const QString& path, int trouble)
{
    m_databasePath = path;
    if (trouble != 0) {
        Q_EMIT this->trouble(trouble);
    }
    if (!ok) {
        qCWarning(lcCatalogue) << "the station list cannot be opened at" << m_databasePath;
        return;
    }
    m_connection = std::make_unique<core::db::Connection>();
    if (!schema::open(*m_connection, m_databasePath)) {
        m_connection.reset();
        return;
    }
    m_reader = std::make_unique<CatalogueReader>(*m_connection);
    Q_EMIT ready();
    onWorker([worker = m_worker, seed = m_seedPath] { worker->installSeed(seed); });
}

void Catalogue::stop()
{
    m_livePause.stop();
    m_refreshCheck.stop();
    if (m_thread != nullptr) {
        onWorker([worker = m_worker] { worker->close(); });
        m_thread->quit();
        m_thread->wait();
        delete m_thread;
        m_thread = nullptr;
        m_worker = nullptr;
    }
    m_reader.reset();
    m_connection.reset();
}

void Catalogue::setAutoRefresh(bool on, int hours)
{
    m_autoRefresh = on;
    m_refreshHours = std::max(1, hours);
}

void Catalogue::searchLive(const StationQuery& query)
{
    m_liveQuery = query;
    if (!m_searchOnline) {
        return;
    }
    // A new keystroke drops the request for the older text.
    if (m_liveRequest != 0) {
        m_directory->cancel(std::exchange(m_liveRequest, 0));
    }
    m_livePause.start();
}

void Catalogue::cancelLiveSearch()
{
    m_livePause.stop();
    if (m_liveRequest != 0) {
        m_directory->cancel(std::exchange(m_liveRequest, 0));
    }
}

void Catalogue::startLiveSearch()
{
    if (m_liveQuery.text.trimmed().isEmpty() && m_liveQuery.tag.isEmpty() &&
        m_liveQuery.countryCode.isEmpty() && m_liveQuery.language.isEmpty()) {
        return; // the whole list is already here
    }
    Q_EMIT liveSearchStarted(m_liveQuery.text);
    m_liveRequest = m_directory->search(m_liveQuery, kLiveLimit);
}

void Catalogue::onStationsReceived(DirectoryClient::Id id, const StationList& stations)
{
    if (id == m_liveRequest) {
        m_liveRequest = 0;
        m_toldOffline = false;
        const quint64 token = ++m_lastToken;
        m_liveTexts.insert(token, m_liveQuery.text);
        onWorker([worker = m_worker, token, stations] { worker->merge(token, stations); });
        return;
    }
    if (const auto it = m_resolving.constFind(id); it != m_resolving.cend()) {
        const QString uuid = *it;
        const auto found = std::find_if(stations.cbegin(), stations.cend(),
                                        [&uuid](const Station& s) { return s.uuid == uuid; });
        if (found != stations.cend()) {
            onWorker([worker = m_worker, stations] { worker->merge(0, stations); });
            finishResolve(id, uuid, QUrl(found->playUrl()), true);
        } else {
            onFailed(id);
        }
    }
}

void Catalogue::onFailed(DirectoryClient::Id id)
{
    if (id == m_liveRequest) {
        m_liveRequest = 0;
        if (!m_toldOffline) {
            m_toldOffline = true;
            Q_EMIT liveSearchUnavailable(m_liveQuery.text);
        }
        return;
    }
    if (const auto it = m_resolving.constFind(id); it != m_resolving.cend()) {
        finishResolve(id, *it, {}, false);
    }
}

void Catalogue::resolveForPlay(const QString& uuid)
{
    if (!m_reportPlays) {
        QTimer::singleShot(0, this, [this, uuid] {
            QUrl address;
            if (m_reader) {
                if (const auto saved = m_reader->station(uuid)) {
                    address = QUrl(saved->playUrl());
                }
            }
            Q_EMIT playAddress(uuid, address, false);
        });
        return;
    }
    const DirectoryClient::Id id = m_directory->reportClick(uuid);
    m_resolving.insert(id, uuid);
    QTimer::singleShot(kResolveWaitMs, this, [this, id, uuid] {
        if (m_resolving.contains(id)) {
            // Too slow: play the saved address. The play is still counted when the answer comes.
            finishResolve(id, uuid, {}, false);
        }
    });
}

void Catalogue::finishResolve(DirectoryClient::Id id, const QString& uuid, const QUrl& stream, bool fresh)
{
    if (!m_resolving.remove(id)) {
        return;
    }
    QUrl address = stream;
    if (address.isEmpty() && m_reader) {
        if (const auto saved = m_reader->station(uuid)) {
            address = QUrl(saved->playUrl());
        }
    }
    Q_EMIT playAddress(uuid, address, fresh && !stream.isEmpty());
}

void Catalogue::recordPlayFailure(const QString& uuid)
{
    onWorker([worker = m_worker, uuid] { worker->recordFailure(uuid, QDateTime::currentDateTimeUtc()); });
}

void Catalogue::recordPlaySuccess(const QString& uuid)
{
    onWorker([worker = m_worker, uuid] { worker->recordSuccess(uuid); });
}

void Catalogue::hideStation(const QString& uuid, const QString& name)
{
    onWorker([worker = m_worker, uuid, name] { worker->setHidden(uuid, name, true); });
}

void Catalogue::showStation(const QString& uuid)
{
    onWorker([worker = m_worker, uuid] { worker->setHidden(uuid, {}, false); });
}

void Catalogue::vote(const QString& uuid)
{
    m_directory->vote(uuid);
}

void Catalogue::refreshNow()
{
    if (m_refreshing || m_worker == nullptr) {
        return;
    }
    m_refreshing = true;
    Q_EMIT refreshStarted();
    m_directory->withServers([this](const QList<QUrl>& servers) {
        onWorker([worker = m_worker, servers, agent = m_directory->userAgent()] {
            worker->refresh(servers, agent, kRefreshTimeoutMs);
        });
    });
}

void Catalogue::refreshIfDue()
{
    if (!m_autoRefresh || m_refreshing || !m_reader) {
        return;
    }
    const QDateTime last = refreshedAt();
    const qint64 age = last.isValid() ? last.secsTo(QDateTime::currentDateTimeUtc()) : -1;
    // A last update in the future means the clock was set back: its age is not known, so it is due.
    if (!last.isValid() || age < 0 || age >= qint64{m_refreshHours} * 3600) {
        refreshNow();
    }
}

QDateTime Catalogue::refreshedAt() const
{
    if (!m_reader) {
        return {};
    }
    bool ok = false;
    const qint64 seconds = m_reader->meta(schema::kMetaRefreshedAt).toLongLong(&ok);
    return ok ? QDateTime::fromSecsSinceEpoch(seconds, QTimeZone::UTC) : QDateTime();
}

} // namespace radiobox::services::catalogue
