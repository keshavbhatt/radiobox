#pragma once

#include "core/db/trouble.h"
#include "services/catalogue/station.h"
#include "services/library/library_types.h"

#include <QList>
#include <QObject>
#include <QString>

#include <memory>
#include <optional>

class QTemporaryDir;

namespace radiobox::core::db {
class Checkpointer;
class Connection;
}

namespace radiobox::services::library {

class History;

/// What the user keeps, in SQLite in the data folder (library.sqlite): favourites in folders,
/// in the user's order with pins first, stations added by address, the user's changes to any
/// station (name, address, picture, loudness), and the histories (history()). Every station is
/// kept as a copy, so favourites play on when the directory drops a station. Synchronous and
/// small: fine on the GUI thread.
///
/// Removing a favourite or an own station can be undone until the library is next opened:
/// remove...() hides it, undoRemove() brings it back, open() forgets what was removed before.
class Library : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Library)

public:
    static constexpr int kSchemaVersion = 1;
    static constexpr int kMinLoudness = -100;
    static constexpr int kMaxLoudness = 100;

    explicit Library(QObject* parent = nullptr);
    ~Library() override;

    /// Opens (creating, migrating) the library; default: library.sqlite in the data folder.
    /// A damaged file is moved aside and a new one made; a file that cannot be used (newer,
    /// locked, in a folder that cannot be written) is left alone and an empty stand-in in a
    /// temporary folder takes its place for the session. problem() says which.
    bool open(const QString& path = {});

    /// What went wrong at the last open(), for the listener to be told.
    struct Problem
    {
        core::db::Trouble trouble = core::db::Trouble::None;
        /// The user's library file.
        QString file;
        /// Where a damaged file was moved to.
        QString keptAs;
    };
    [[nodiscard]] const Problem& problem() const { return m_problem; }
    /// The session's changes go to a stand-in and are lost at the end.
    [[nodiscard]] bool isStandIn() const { return m_standIn != nullptr; }
    /// Opens a library another Library keeps open, to read it on another thread: nothing is
    /// tidied, and nothing should be written through this one.
    bool openToRead(const QString& path);
    void close();
    [[nodiscard]] bool isOpen() const;
    [[nodiscard]] const core::db::Connection& connection() const { return *m_connection; }
    [[nodiscard]] History& history() const { return *m_history; }

    // Stations
    /// The library's copy of a directory station, made or brought up to date (the user's own
    /// changes stay); its id.
    qint64 remember(const catalogue::Station& station);
    [[nodiscard]] std::optional<LibraryStation> station(qint64 id) const;
    [[nodiscard]] std::optional<LibraryStation> stationByUuid(const QString& uuid) const;

    struct NewStation
    {
        QString name;
        QString url;
        QString picture;
        QString tags;
        qint64 folderId = 0;
    };
    /// A station added by its address. It goes into Favourites, at the end. Returns its id.
    qint64 addOwnStation(const NewStation& station);

    struct Edit
    {
        std::optional<QString> name;
        std::optional<QString> url;
        std::optional<QString> tags;
        std::optional<QString> picture; ///< empty: the station's own picture again
        std::optional<QString> homepage;
    };
    bool editStation(qint64 id, const Edit& edit);
    /// -100 to 100: percent louder or quieter than the other stations (0: the same).
    bool setLoudness(qint64 id, int percent);
    /// The name the user gave a listed station elsewhere (a playlist from another app), kept as
    /// their own edit. Runs inside the caller's transaction and tells nobody: for an import.
    bool keepNameGiven(qint64 id, const QString& name);
    /// A station added by address, removed with a way back; also leaves Favourites.
    bool removeOwnStation(qint64 id);

    // Favourites
    [[nodiscard]] bool isFavourite(qint64 id) const;
    [[nodiscard]] bool isFavouriteUuid(const QString& uuid) const;
    /// Adds at the end (of the folder's stations too). Returns the station's id.
    qint64 addFavourite(const catalogue::Station& station, qint64 folderId = 0);
    bool addFavourite(qint64 id, qint64 folderId = 0);
    /// Removed with a way back (undoRemove()).
    bool removeFavourite(qint64 id);
    bool undoRemove(qint64 id);
    /// Pinned first, then in the user's order. folderId 0: all of them.
    [[nodiscard]] QList<LibraryStation> favourites(qint64 folderId = 0) const;
    [[nodiscard]] int favouriteCount(qint64 folderId = 0) const;
    bool setPinned(qint64 id, bool pinned);
    /// Moves a favourite to `index` in favourites(folderId): Move up, Move down, a drag.
    bool moveFavourite(qint64 id, int index, qint64 folderId = 0);
    bool moveUp(qint64 id, qint64 folderId = 0);
    bool moveDown(qint64 id, qint64 folderId = 0);
    bool setFolder(qint64 id, qint64 folderId);
    enum class Order
    {
        Name,
        MostPlayed,
    };
    /// Sorts the favourites once (the order can be changed again by hand).
    bool sortFavourites(Order order);

    // Folders
    [[nodiscard]] QList<Folder> folders() const;
    qint64 addFolder(const QString& name);
    /// The folder of that name, made when there is none.
    qint64 folderNamed(const QString& name);
    bool renameFolder(qint64 id, const QString& name);
    /// The favourites in it stay, in no folder.
    bool removeFolder(qint64 id);
    bool moveFolder(qint64 id, int index);

    /// Forgets stations that are neither favourites nor in the histories, and what was removed.
    void tidy();
    /// Tells every view to read again (after a backup was restored into the database).
    void announceRestore();

Q_SIGNALS:
    void favouritesChanged();
    void foldersChanged();
    void stationChanged(qint64 id);

private:
    [[nodiscard]] QList<qint64> orderedIds(qint64 folderId) const;
    bool writeOrder(const QList<qint64>& ids);
    [[nodiscard]] int nextPosition() const;
    [[nodiscard]] QList<LibraryStation> selectStations(const QString& where,
                                                       const QVariantList& values) const;

    bool openFile(const QString& file);
    [[nodiscard]] bool writable() const;

    std::unique_ptr<core::db::Connection> m_connection;
    std::unique_ptr<core::db::Checkpointer> m_checkpointer;
    std::unique_ptr<History> m_history;
    std::unique_ptr<QTemporaryDir> m_standIn;
    Problem m_problem;
};

} // namespace radiobox::services::library
