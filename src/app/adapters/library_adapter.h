#pragma once

#include "ui/model/sources.h"

#include "services/library/station_formats.h"

#include <QHash>
#include <QSet>

#include <optional>

namespace radiobird::services::catalogue {
class Catalogue;
struct Station;
} // namespace radiobird::services::catalogue

namespace radiobird::services::library {
class Library;
struct LibraryStation;
} // namespace radiobird::services::library

namespace radiobird::app {

class AddressChecker;

/// The user's own stations as the interface sees them, over the library service. A station of
/// the directory is copied into the library when it becomes a favourite or plays.
class LibraryAdapter : public ui::model::Library
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(LibraryAdapter)

public:
    LibraryAdapter(services::library::Library& library, services::catalogue::Catalogue& catalogue,
                   QObject* parent = nullptr);
    ~LibraryAdapter() override;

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
    void checkAddress(const QString& address) override;
    void cancelAddressCheck() override;
    ui::model::Station addStation(const ui::model::StationDetails& details) override;
    void editStation(const ui::model::Station& station, const ui::model::StationDetails& details) override;
    void setLoudness(const ui::model::Station& station, int percent) override;
    void removeStation(const ui::model::Station& station) override;
    [[nodiscard]] QList<ui::model::ImportSource> importSources() const override;
    ui::model::ImportRead readImport(const QString& path, const QString& app = {}) override;
    ui::model::TransferResult importRead(const QString& folderId, const QString& newFolder, bool check) override;
    ui::model::TransferResult exportFavourites(const QString& folderId, ui::model::ExportFormat format,
                                               const QString& path) override;
    ui::model::TransferResult backUp(const QString& path) override;
    [[nodiscard]] QList<ui::model::SongPlay> songHistory(const QString& search = {}) const override;
    [[nodiscard]] int songHistoryCount(const QString& search = {}) const override;
    [[nodiscard]] QList<ui::model::StationPlay> stationHistory(const QString& search = {}) const override;
    [[nodiscard]] int stationHistoryCount() const override;
    void clearSongHistory() override;
    void clearStationHistory() override;
    ui::model::TransferResult exportSongs(const QString& path, bool csv) override;
    /// The songs as exportSongs() writes them.
    [[nodiscard]] static QByteArray songsText(const QList<ui::model::SongPlay>& songs, bool csv);
    /// Where the pictures of a restored backup go.
    void setPictureFolder(const QString& folder) { m_pictureFolder = folder; }
    [[nodiscard]] ui::model::Stations recentlyPlayed(int count) const override;

    /// The library's id of the station, copying it from the directory first when it is not kept
    /// yet; 0 when it is known nowhere.
    qint64 remember(const ui::model::Station& station);
    /// The library's id of the station when it is kept, else 0.
    [[nodiscard]] qint64 libraryId(const QString& stationId) const;
    /// The station as the directory lists it, else as the library keeps it.
    [[nodiscard]] std::optional<services::catalogue::Station> serviceStation(const QString& stationId) const;
    [[nodiscard]] services::library::Library& library() const { return m_library; }

private:
    void readFavourites();

    services::library::Library& m_library;
    services::catalogue::Catalogue& m_catalogue;
    QSet<QString> m_favouriteIds;
    AddressChecker* m_checker;
    /// What readImport() read: stations, or a backup's bytes.
    QList<services::library::formats::ImportedStation> m_pending;
    QByteArray m_pendingBackup;
    QString m_pictureFolder;
    /// Imported stations whose addresses are still to be tried, and the checker that tries them.
    QStringList m_toTry;
    QHash<QString, QString> m_tryUuid;
    AddressChecker* m_tryer;
};

} // namespace radiobird::app
