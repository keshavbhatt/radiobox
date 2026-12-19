#pragma once

#include "services/catalogue/catalogue_reader.h"
#include "services/catalogue/directory_client.h"
#include "services/catalogue/station.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUrl>

#include <memory>

class QThread;

namespace radiobox::core::db {
class Connection;
}

namespace radiobox::services::catalogue {

class CatalogueWorker;

/// The station list, for the screens: a local copy that answers at once (reader()), the
/// directory asked on top of it when online, and the local marks of the user.
///
/// - reader() runs the searches and browse lists the screens show, on the calling thread.
/// - searchLive() sends the same query to the directory after a typing pause; what comes back
///   is merged into the local copy and reported by liveSearchFinished() with the new stations,
///   to be added below the rows already shown. Offline, liveSearchUnavailable() says so, once.
/// - resolveForPlay() gets a station's current address before it plays, which counts the play
///   in the directory; playAddress() answers within a short wait, with the saved address when
///   the directory is slow or away. With plays not counted, nothing is asked: the saved address
///   plays, so the directory never learns which station plays.
/// - The whole list is fetched again in the background when older than a day.
class Catalogue : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Catalogue)

public:
    static constexpr int kLivePauseMs = 400;
    static constexpr int kResolveWaitMs = 2500;
    static constexpr int kLiveLimit = 100;

    explicit Catalogue(QObject* parent = nullptr);
    ~Catalogue() override;

    /// Opens the database (default: catalogue.sqlite in the data folder) and, when it has no
    /// stations, fills it from the seed (empty: the one the app ships, see seed::bundledPath()).
    /// ready() follows when the database is open, stationsChanged() when the seed is in.
    void start(const QString& databasePath = {}, const QString& seedPath = {});
    void stop();
    [[nodiscard]] bool isReady() const { return m_reader != nullptr; }
    /// The file the list is kept in, once ready (a stand-in when the usual one could not be used).
    [[nodiscard]] QString databasePath() const { return m_databasePath; }
    /// Valid after ready().
    [[nodiscard]] const CatalogueReader& reader() const { return *m_reader; }
    [[nodiscard]] DirectoryClient* directory() const { return m_directory; }
    [[nodiscard]] DirectoryClient::Reach reach() const { return m_directory->reach(); }

    /// "Search the online list too" (on by default).
    void setSearchOnline(bool on) { m_searchOnline = on; }
    [[nodiscard]] bool searchesOnline() const { return m_searchOnline; }
    /// "Count my plays in the station list" (on by default).
    void setReportPlays(bool on) { m_reportPlays = on; }
    [[nodiscard]] bool reportsPlays() const { return m_reportPlays; }
    /// "Update the list every day" (on by default), and how old the list may get.
    void setAutoRefresh(bool on, int hours = 24);
    [[nodiscard]] bool refreshesDaily() const { return m_autoRefresh; }

    void searchLive(const StationQuery& query);
    void cancelLiveSearch();

    void resolveForPlay(const QString& uuid);
    /// A play that failed (no sound) or worked: the "not answering lately" mark.
    void recordPlayFailure(const QString& uuid);
    void recordPlaySuccess(const QString& uuid);
    /// "Never show this station", and Show them in Settings.
    void hideStation(const QString& uuid, const QString& name);
    void showStation(const QString& uuid);
    void vote(const QString& uuid);

    void refreshNow();
    void refreshIfDue();
    [[nodiscard]] bool isRefreshing() const { return m_refreshing; }
    /// The first start: the bundled list is being put in, its most played stations already are.
    /// stationsChanged() comes when it starts and when it is done.
    [[nodiscard]] bool isSettingUp() const { return m_settingUp; }
    /// When the list in use was fetched; invalid before ready().
    [[nodiscard]] QDateTime refreshedAt() const;

Q_SIGNALS:
    void ready();
    /// The usual file could not be used as it was (core::db::Trouble): the list was made again,
    /// or this session keeps it in a temporary folder.
    void trouble(int trouble);
    /// The list was replaced (bundled list installed, refresh done): views ask again. At the
    /// first start it comes twice: the most played stations at once, then the whole list.
    void stationsChanged();
    void liveSearchStarted(const QString& text);
    void liveSearchFinished(const QString& text, const QStringList& added);
    void liveSearchUnavailable(const QString& text);
    void reachChanged(radiobox::services::catalogue::DirectoryClient::Reach reach);
    /// fresh: the directory confirmed the address just now.
    void playAddress(const QString& uuid, const QUrl& stream, bool fresh);
    void refreshStarted();
    void refreshProgress(int stations);
    void refreshFinished(bool ok);
    void hiddenChanged();
    /// `answered`: radio-browser.info answered at all; `ok`: it counted the vote.
    void voted(const QString& uuid, bool ok, bool answered);

private:
    void onOpened(bool ok, const QString& path, int trouble);
    void startLiveSearch();
    void onStationsReceived(DirectoryClient::Id id, const StationList& stations);
    void onFailed(DirectoryClient::Id id);
    void finishResolve(DirectoryClient::Id id, const QString& uuid, const QUrl& stream, bool fresh);
    template <typename Function>
    void onWorker(Function&& function);

    QThread* m_thread = nullptr;
    CatalogueWorker* m_worker = nullptr;
    DirectoryClient* m_directory;
    std::unique_ptr<core::db::Connection> m_connection;
    std::unique_ptr<CatalogueReader> m_reader;
    QString m_databasePath;
    QString m_seedPath;

    QTimer m_livePause;
    QTimer m_refreshCheck;
    StationQuery m_liveQuery;
    DirectoryClient::Id m_liveRequest = 0;
    QHash<quint64, QString> m_liveTexts; ///< merge token -> the text it was for
    quint64 m_lastToken = 0;
    QHash<DirectoryClient::Id, QString> m_resolving; ///< request -> station
    bool m_searchOnline = true;
    bool m_reportPlays = true;
    bool m_autoRefresh = true;
    int m_refreshHours = 24;
    bool m_refreshing = false;
    bool m_settingUp = false;
    bool m_toldOffline = false;
};

} // namespace radiobox::services::catalogue
