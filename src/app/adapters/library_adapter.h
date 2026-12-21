#pragma once

#include "ui/model/sources.h"

#include "services/library/station_formats.h"

#include <QHash>
#include <QSet>

#include <functional>
#include <memory>
#include <optional>

class QThread;

namespace radiobox::core {
class Settings;
}

namespace radiobox::services::catalogue {
class Catalogue;
struct Station;
} // namespace radiobox::services::catalogue

namespace radiobox::services::library {
class Library;
struct LibraryStation;
struct SongPlay;
} // namespace radiobox::services::library

namespace radiobox::app {

class AddressChecker;

/// The user's own stations as the interface sees them, over the library service. A station of
/// the directory is copied into the library when it becomes a favourite or plays.
class LibraryAdapter : public ui::model::Library
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(LibraryAdapter)

public:
    /// With `readerFile` (the library's file), the favourites, folders and histories are read on
    /// a thread of their own with their own connection: the getters answer from what was read
    /// last, and the change signals follow each new reading. Without it they are read on this
    /// thread at each change.
    LibraryAdapter(services::library::Library& library, services::catalogue::Catalogue& catalogue,
                   const QString& readerFile = {}, QObject* parent = nullptr);
    ~LibraryAdapter() override;
    /// The settings a full backup carries and a restore brings back.
    void setSettings(core::Settings* settings) { m_settings = settings; }

    [[nodiscard]] bool favouritesKnown() const override { return m_kept != nullptr; }
    [[nodiscard]] ui::model::Stations favourites() const override;
    [[nodiscard]] ui::model::Stations favouritesIn(const QString& folderId) const override;
    [[nodiscard]] int favouriteCount(const QString& folderId) const override;
    [[nodiscard]] bool isFavourite(const QString& stationId) const override;
    void setFavourite(const ui::model::Station& station, bool favourite) override;
    void undoRemove(const ui::model::Station& station) override;
    void setPinned(const ui::model::Station& station, bool pinned) override;
    void moveFavourite(const ui::model::Station& station, int index, const QString& folderId) override;
    void moveToFolder(const ui::model::Station& station, const QString& folderId) override;
    void sortFavourites(ui::model::FavouriteOrder order) override;
    [[nodiscard]] QList<ui::model::Folder> folders() const override;
    QString addFolder(const QString& name) override;
    bool renameFolder(const QString& folderId, const QString& name) override;
    bool removeFolder(const QString& folderId) override;
    void undoRemoveFolder() override;
    void checkAddress(const QString& address) override;
    void cancelAddressCheck() override;
    ui::model::Station addStation(const ui::model::StationDetails& details) override;
    void editStation(const ui::model::Station& station, const ui::model::StationDetails& details) override;
    void setLoudness(const ui::model::Station& station, int percent) override;
    void removeStation(const ui::model::Station& station) override;
    ui::model::ImportRead readImport(const QString& path, const QString& app = {}) override;
    ui::model::TransferResult importRead(const QString& folderId, const QString& newFolder, bool check) override;
    ui::model::TransferResult exportFavourites(const QString& folderId, ui::model::ExportFormat format,
                                               const QString& path) override;
    ui::model::TransferResult backUp(const QString& path) override;
    [[nodiscard]] QList<ui::model::SongPlay> songHistory(const QString& search = {},
                                                         const QString& stationId = {}) const override;
    [[nodiscard]] int songHistoryCount(const QString& search = {}, const QString& stationId = {}) const override;
    [[nodiscard]] QString coverFile(const ui::model::Song& song) const override;
    /// Where song covers are saved (SongArtwork::setCacheFolder()), for History's pictures.
    void setCoverFolder(const QString& folder) { m_coverFolder = folder; }
    [[nodiscard]] QList<ui::model::StationPlay> stationHistory(const QString& search = {}) const override;
    [[nodiscard]] int stationHistoryCount() const override;
    void clearSongHistory() override;
    void clearStationHistory() override;
    ui::model::TransferResult exportSongs(const QString& path, bool csv, const QString& search,
                                          const QString& stationId = {}) override;
    quint64 requestHistoryDays(bool songs, const QString& search, const QString& stationId = {}) override;
    quint64 requestHistoryPage(bool songs, const QString& search, int offset, int count,
                               const QString& stationId = {}) override;
    /// The songs as exportSongs() writes them.
    [[nodiscard]] static QByteArray songsText(const QList<ui::model::SongPlay>& songs, bool csv);
    /// The library's own picture folder: a picture chosen for a station is copied there, a
    /// backup carries pictures only from there and a restore writes them there.
    void setPictureFolder(const QString& folder) { m_pictureFolder = folder; }
    [[nodiscard]] ui::model::Stations recentlyPlayed(int count) const override;

    /// The library's id of the station, copying it from the directory first when it is not kept
    /// yet; 0 when it is known nowhere.
    qint64 remember(const ui::model::Station& station);
    /// The library's id of the station when it is kept, else 0.
    [[nodiscard]] qint64 libraryId(const QString& stationId) const;
    /// The library id History's songs are narrowed to: 0 for every station, -1 for one not kept.
    [[nodiscard]] qint64 historyStation(const QString& stationId) const;
    /// The station as the directory lists it, else as the library keeps it.
    [[nodiscard]] std::optional<services::catalogue::Station> serviceStation(const QString& stationId) const;
    [[nodiscard]] services::library::Library& library() const { return m_library; }

    /// How many stations played lately and songs of the history are kept read ahead.
    static constexpr int kRecentKept = 50;
    static constexpr int kSongsKept = 500;

private:
    /// The picture the user chose for a station, as a copy in the picture folder.
    [[nodiscard]] QString keepPicture(const QString& chosen) const;
    /// The favourites and folders as last read.
    struct Kept
    {
        ui::model::Stations favourites;
        QHash<QString, ui::model::Stations> byFolder;
        QList<ui::model::Folder> folders;
        QSet<QString> ids;
    };
    /// What was played, as last read.
    struct Played
    {
        ui::model::Stations recent;
        QList<ui::model::SongPlay> songs;
        int songCount = 0;
        int stationCount = 0;
    };
    struct Reader;
    void startReader(const QString& file);
    [[nodiscard]] static Kept readKept(const services::library::Library& library);
    [[nodiscard]] static Played readPlayed(const services::library::Library& library);
    [[nodiscard]] static QList<ui::model::SongPlay> songPlays(const services::library::Library& library,
                                                             const QList<services::library::SongPlay>& songs);
    /// Runs `work` with the reader's library on its thread, or with this one after the event
    /// loop's turn when there is no reader.
    void onReader(std::function<void(const services::library::Library&)> work);
    void refreshKept();
    void refreshPlayed();
    void takeKept(const std::shared_ptr<const Kept>& kept);
    void takePlayed(const std::shared_ptr<const Played>& played);

    services::library::Library& m_library;
    services::catalogue::Catalogue& m_catalogue;
    core::Settings* m_settings = nullptr;
    QSet<QString> m_favouriteIds;
    std::shared_ptr<const Kept> m_kept;
    std::shared_ptr<const Played> m_played;
    /// A reading under way, and whether another must follow it.
    bool m_keptBusy = false;
    bool m_keptAgain = false;
    bool m_playedBusy = false;
    bool m_playedAgain = false;
    QThread* m_readerThread = nullptr;
    QObject* m_readerContext = nullptr;
    std::shared_ptr<Reader> m_reader;
    quint64 m_historyTicket = 0;
    AddressChecker* m_checker;
    /// What readImport() read: stations, or a backup's bytes.
    QList<services::library::formats::ImportedStation> m_pending;
    QByteArray m_pendingBackup;
    QString m_pictureFolder;
    QString m_coverFolder;
    /// The folder deleted last, for Undo: its name, its place and its stations.
    struct RemovedFolder
    {
        QString name;
        int index = 0;
        QList<qint64> stations;
    };
    std::optional<RemovedFolder> m_removedFolder;
    /// Imported stations whose addresses are still to be tried, and the checker that tries them.
    QStringList m_toTry;
    QHash<QString, QString> m_tryUuid;
    /// The imported stations being tried: how many in all, tried, and did not play.
    int m_tryTotal = 0;
    int m_tryDone = 0;
    int m_tryFailed = 0;
    AddressChecker* m_tryer;
};

} // namespace radiobox::app
