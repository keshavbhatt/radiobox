#include "app/adapters/library_adapter.h"

#include "app/adapters/address_checker.h"
#include "app/adapters/convert.h"
#include "core/settings/settings.h"
#include "services/catalogue/catalogue.h"
#include "services/catalogue/catalogue_reader.h"
#include "services/library/history.h"
#include "services/library/backup.h"
#include "services/library/importer.h"
#include "services/library/library.h"
#include "services/library/other_apps.h"
#include "services/player/song_artwork.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QThread>

#include <limits>
#include <utility>

namespace radiobox::app {

namespace lib = services::library;
using namespace Qt::StringLiterals;
using ui::model::Stations;

LibraryAdapter::LibraryAdapter(lib::Library& library, services::catalogue::Catalogue& catalogue,
                               const QString& readerFile, QObject* parent)
    : ui::model::Library(parent)
    , m_library(library)
    , m_catalogue(catalogue)
    , m_checker(new AddressChecker(this))
    , m_tryer(new AddressChecker(this))
{
    // Imported stations are tried one after another; a directory station that does not play
    // is marked as not answering.
    connect(m_tryer, &AddressChecker::checked, this, [this](const ui::model::AddressCheck& check) {
        const QString uuid = m_tryUuid.take(check.address);
        if (!uuid.isEmpty()) {
            if (check.plays) {
                m_catalogue.recordPlaySuccess(uuid);
            } else {
                m_catalogue.recordPlayFailure(uuid);
            }
        }
        ++m_tryDone;
        if (!check.plays) {
            ++m_tryFailed;
        }
        Q_EMIT importCheckProgress(m_tryDone, m_tryTotal, m_tryFailed);
        if (!m_toTry.isEmpty()) {
            m_tryer->check(m_toTry.takeFirst());
        }
    });
    connect(m_checker, &AddressChecker::checked, this, [this](ui::model::AddressCheck check) {
        // A station the list knows is offered under its listed name, not the stream's own
        // announcement (which may be a whole sentence).
        if (check.plays && m_catalogue.isReady()) {
            if (const auto listed = m_catalogue.reader().stationAt(check.address)) {
                check.listed = convert::toModel(*listed);
                check.name = listed->name;
                // Kept as that station, it shows the list's styles unless the listener changes them.
                if (const QString styles = convert::styleLine(listed->tags); !styles.isEmpty()) {
                    check.style = styles;
                }
            }
        }
        Q_EMIT addressChecked(check);
    });
    // Each change is read again, and the views hear of it once it is read.
    connect(&m_library, &lib::Library::favouritesChanged, this, &LibraryAdapter::refreshKept);
    connect(&m_library, &lib::Library::foldersChanged, this, &LibraryAdapter::refreshKept);
    connect(&m_library, &lib::Library::stationChanged, this, &LibraryAdapter::refreshKept);
    if (m_library.isOpen()) {
        connect(&m_library.history(), &lib::History::stationsChanged, this, &LibraryAdapter::refreshPlayed);
        connect(&m_library.history(), &lib::History::songsChanged, this, &LibraryAdapter::refreshPlayed);
    }
    if (m_library.isOpen()) {
        startReader(readerFile);
    }
    refreshKept();
    refreshPlayed();
}

/// The reader's own connection to the library, used on its thread alone.
struct LibraryAdapter::Reader
{
    std::unique_ptr<lib::Library> library;
};

LibraryAdapter::~LibraryAdapter()
{
    if (m_readerThread != nullptr) {
        // Closed on its own thread before that thread stops.
        QMetaObject::invokeMethod(
            m_readerContext, [reader = m_reader] { reader->library.reset(); }, Qt::BlockingQueuedConnection);
        m_readerThread->quit();
        m_readerThread->wait();
    }
}

void LibraryAdapter::startReader(const QString& file)
{
    if (m_readerThread != nullptr || file.isEmpty()) {
        return;
    }
    m_reader = std::make_shared<Reader>();
    m_readerThread = new QThread(this);
    m_readerThread->setObjectName(u"library"_s);
    m_readerContext = new QObject;
    m_readerContext->moveToThread(m_readerThread);
    connect(m_readerThread, &QThread::finished, m_readerContext, &QObject::deleteLater);
    m_readerThread->start(QThread::LowPriority);
    QMetaObject::invokeMethod(
        m_readerContext,
        [reader = m_reader, file] {
            auto library = std::make_unique<lib::Library>();
            if (library->openToRead(file)) {
                reader->library = std::move(library);
            }
        },
        Qt::QueuedConnection);
}

void LibraryAdapter::onReader(std::function<void(const lib::Library&)> work)
{
    const auto here = [this, work] {
        if (m_library.isOpen()) {
            work(m_library);
        }
    };
    if (m_readerContext == nullptr) {
        QMetaObject::invokeMethod(this, here, Qt::QueuedConnection);
        return;
    }
    QMetaObject::invokeMethod(
        m_readerContext,
        [this, reader = m_reader, work, here] {
            if (reader->library) {
                work(*reader->library);
            } else {
                // The thread could not open the file: this thread's library, after its turn.
                QMetaObject::invokeMethod(this, here, Qt::QueuedConnection);
            }
        },
        Qt::QueuedConnection);
}

void LibraryAdapter::refreshKept()
{
    if (!m_library.isOpen()) {
        return;
    }
    if (m_readerContext == nullptr) {
        takeKept(std::make_shared<const Kept>(readKept(m_library)));
        return;
    }
    if (m_keptBusy) {
        m_keptAgain = true;
        return;
    }
    m_keptBusy = true;
    onReader([this](const lib::Library& library) {
        auto kept = std::make_shared<const Kept>(readKept(library));
        QMetaObject::invokeMethod(
            this,
            [this, kept] {
                m_keptBusy = false;
                if (std::exchange(m_keptAgain, false)) {
                    refreshKept();
                }
                takeKept(kept);
            },
            Qt::QueuedConnection);
    });
}

void LibraryAdapter::refreshPlayed()
{
    if (!m_library.isOpen()) {
        return;
    }
    if (m_readerContext == nullptr) {
        takePlayed(std::make_shared<const Played>(readPlayed(m_library)));
        return;
    }
    if (m_playedBusy) {
        m_playedAgain = true;
        return;
    }
    m_playedBusy = true;
    onReader([this](const lib::Library& library) {
        auto played = std::make_shared<const Played>(readPlayed(library));
        QMetaObject::invokeMethod(
            this,
            [this, played] {
                m_playedBusy = false;
                if (std::exchange(m_playedAgain, false)) {
                    refreshPlayed();
                }
                takePlayed(played);
            },
            Qt::QueuedConnection);
    });
}

void LibraryAdapter::takeKept(const std::shared_ptr<const Kept>& kept)
{
    m_kept = kept;
    m_favouriteIds = kept->ids;
    Q_EMIT favouritesChanged();
    Q_EMIT foldersChanged();
}

void LibraryAdapter::takePlayed(const std::shared_ptr<const Played>& played)
{
    m_played = played;
    Q_EMIT historyChanged();
}

namespace {

/// How much of a file is read to tell a backup from a list of stations.
constexpr qint64 kBackupPeek = 512;
/// A chosen picture up to this size is kept as it is (a backup carries up to 2 MiB); a larger
/// one is kept as a PNG of this many pixels a side at most.
constexpr qint64 kLargestKeptPicture = 2LL * 1024 * 1024;
constexpr int kKeptPictureSide = 1024;

qint64 folderOf(const QString& folderId)
{
    return folderId.isEmpty() ? 0 : folderId.toLongLong();
}

} // namespace

Stations LibraryAdapter::favourites() const
{
    return m_kept ? m_kept->favourites : Stations();
}

Stations LibraryAdapter::favouritesIn(const QString& folderId) const
{
    if (!m_kept) {
        return {};
    }
    return folderId.isEmpty() ? m_kept->favourites : m_kept->byFolder.value(folderId);
}

int LibraryAdapter::favouriteCount(const QString& folderId) const
{
    return static_cast<int>(favouritesIn(folderId).size());
}

LibraryAdapter::Kept LibraryAdapter::readKept(const lib::Library& library)
{
    Kept kept;
    for (const lib::LibraryStation& s : library.favourites()) {
        const ui::model::Station station = convert::toModel(s);
        kept.favourites << station;
        kept.ids.insert(station.id);
        if (!station.folderId.isEmpty()) {
            kept.byFolder[station.folderId] << station;
        }
    }
    for (const lib::Folder& f : library.folders()) {
        kept.folders << ui::model::Folder{QString::number(f.id), f.name, f.stations};
    }
    return kept;
}

void LibraryAdapter::undoRemove(const ui::model::Station& station)
{
    if (const qint64 id = libraryId(station.id); id != 0) {
        m_favouriteIds.insert(station.id);
        m_library.undoRemove(id);
    }
}

void LibraryAdapter::setPinned(const ui::model::Station& station, bool pinned)
{
    if (const qint64 id = libraryId(station.id); id != 0) {
        m_library.setPinned(id, pinned);
    }
}

void LibraryAdapter::moveFavourite(const ui::model::Station& station, int index, const QString& folderId)
{
    if (const qint64 id = libraryId(station.id); id != 0) {
        m_library.moveFavourite(id, index, folderOf(folderId));
    }
}

void LibraryAdapter::moveToFolder(const ui::model::Station& station, const QString& folderId)
{
    if (const qint64 id = libraryId(station.id); id != 0) {
        m_library.setFolder(id, folderOf(folderId));
    }
}

void LibraryAdapter::sortFavourites(ui::model::FavouriteOrder order)
{
    if (m_library.isOpen()) {
        m_library.sortFavourites(order == ui::model::FavouriteOrder::Name ? lib::Library::Order::Name
                                                                          : lib::Library::Order::MostPlayed);
    }
}

QList<ui::model::Folder> LibraryAdapter::folders() const
{
    return m_kept ? m_kept->folders : QList<ui::model::Folder>();
}

QString LibraryAdapter::addFolder(const QString& name)
{
    if (!m_library.isOpen()) {
        return {};
    }
    const qint64 id = m_library.addFolder(name);
    return id != 0 ? QString::number(id) : QString();
}

bool LibraryAdapter::renameFolder(const QString& folderId, const QString& name)
{
    return m_library.isOpen() && m_library.renameFolder(folderOf(folderId), name);
}

bool LibraryAdapter::removeFolder(const QString& folderId)
{
    if (!m_library.isOpen()) {
        return false;
    }
    const QList<ui::model::Folder> all = folders();
    RemovedFolder removed;
    for (int i = 0; i < all.size(); ++i) {
        if (all.at(i).id == folderId) {
            removed.name = all.at(i).name;
            removed.index = i;
        }
    }
    const Stations held = favouritesIn(folderId);
    for (const ui::model::Station& station : held) {
        if (const qint64 id = libraryId(station.id); id != 0) {
            removed.stations << id;
        }
    }
    // The database sets its stations' folder to none: they stay in Favourites.
    if (removed.name.isEmpty() || !m_library.removeFolder(folderOf(folderId))) {
        return false;
    }
    m_removedFolder = removed;
    return true;
}

void LibraryAdapter::undoRemoveFolder()
{
    if (!m_removedFolder || !m_library.isOpen()) {
        return;
    }
    const RemovedFolder removed = *m_removedFolder;
    m_removedFolder.reset();
    const qint64 folder = m_library.addFolder(removed.name);
    if (folder == 0) {
        return;
    }
    m_library.moveFolder(folder, removed.index);
    for (const qint64 station : removed.stations) {
        m_library.setFolder(station, folder);
    }
}

bool LibraryAdapter::isFavourite(const QString& stationId) const
{
    return m_favouriteIds.contains(stationId);
}

std::optional<services::catalogue::Station> LibraryAdapter::serviceStation(const QString& stationId) const
{
    if (convert::libraryIdOf(stationId) == 0 && m_catalogue.isReady()) {
        if (auto listed = m_catalogue.reader().station(stationId)) {
            return listed;
        }
    }
    if (!m_library.isOpen()) {
        return std::nullopt;
    }
    const qint64 own = convert::libraryIdOf(stationId);
    const auto kept = own != 0 ? m_library.station(own) : m_library.stationByUuid(stationId);
    if (!kept) {
        return std::nullopt;
    }
    return kept->toStation();
}

qint64 LibraryAdapter::libraryId(const QString& stationId) const
{
    if (!m_library.isOpen()) {
        return 0;
    }
    if (const qint64 own = convert::libraryIdOf(stationId); own != 0) {
        return own;
    }
    const auto kept = m_library.stationByUuid(stationId);
    return kept ? kept->id : 0;
}

qint64 LibraryAdapter::remember(const ui::model::Station& station)
{
    if (!m_library.isOpen()) {
        return 0;
    }
    if (const qint64 own = convert::libraryIdOf(station.id); own != 0) {
        return own;
    }
    if (m_catalogue.isReady()) {
        if (const auto listed = m_catalogue.reader().station(station.id)) {
            return m_library.remember(*listed);
        }
    }
    return libraryId(station.id);
}

void LibraryAdapter::setFavourite(const ui::model::Station& station, bool favourite)
{
    if (!m_library.isOpen() || favourite == isFavourite(station.id)) {
        return;
    }
    // The heart answers at once; the lists follow when they are read again.
    if (favourite) {
        if (const qint64 id = remember(station); id != 0) {
            m_favouriteIds.insert(station.id);
            m_library.addFavourite(id);
        }
    } else if (const qint64 id = libraryId(station.id); id != 0) {
        m_favouriteIds.remove(station.id);
        m_library.removeFavourite(id);
    }
}

void LibraryAdapter::checkAddress(const QString& address)
{
    m_checker->check(address);
}

void LibraryAdapter::cancelAddressCheck()
{
    m_checker->cancel();
}

QString LibraryAdapter::keepPicture(const QString& chosen) const
{
    if (chosen.isEmpty() || m_pictureFolder.isEmpty()) {
        return chosen;
    }
    const QFileInfo info(chosen);
    const QString folder = QDir(m_pictureFolder).canonicalPath();
    if (!folder.isEmpty() && info.canonicalFilePath().startsWith(folder + u'/')) {
        return chosen;
    }
    if (!info.isFile() || !QDir().mkpath(m_pictureFolder)) {
        return {};
    }
    // A copy of its own: the station keeps its picture when the file moves, and a backup
    // carries it. A large photo is kept as a picture the size a station needs.
    const QString name = u"%1-%2"_s.arg(QString::number(QDateTime::currentMSecsSinceEpoch()), info.fileName());
    const QString kept = QDir(m_pictureFolder).filePath(name);
    if (info.size() <= kLargestKeptPicture) {
        return QFile::copy(chosen, kept) ? kept : QString();
    }
    QImageReader reader(chosen);
    reader.setAutoTransform(true);
    QImage image = reader.read();
    if (image.isNull()) {
        return {};
    }
    if (std::max(image.width(), image.height()) > kKeptPictureSide) {
        image = image.scaled(kKeptPictureSide, kKeptPictureSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    const QString png = QDir(m_pictureFolder).filePath(QFileInfo(name).completeBaseName() + u".png"_s);
    return image.save(png, "PNG") ? png : QString();
}

ui::model::Station LibraryAdapter::addStation(const ui::model::StationDetails& details)
{
    if (!m_library.isOpen()) {
        return {};
    }
    // An address the list knows is that station: its picture, place and votes come with it, and
    // what the listener changed in the sheet is kept as their own edit.
    if (!details.listedId.isEmpty() && m_catalogue.isReady()) {
        if (const auto listed = m_catalogue.reader().station(details.listedId)) {
            const qint64 id = m_library.addFavourite(*listed, folderOf(details.folderId));
            if (id != 0) {
                lib::Library::Edit edit;
                if (!details.name.trimmed().isEmpty() && details.name.trimmed() != listed->name.trimmed()) {
                    edit.name = details.name.trimmed();
                }
                if (details.style.trimmed() != convert::styleLine(listed->tags)) {
                    edit.tags = details.style.trimmed();
                }
                if (!details.picture.isEmpty()) {
                    edit.picture = keepPicture(details.picture);
                }
                if (edit.name || edit.tags || edit.picture) {
                    m_library.editStation(id, edit);
                }
                const auto kept = m_library.station(id);
                return kept ? convert::toModel(*kept) : ui::model::Station{};
            }
        }
    }
    lib::Library::NewStation station;
    station.name = details.name.trimmed();
    station.url = details.address.trimmed();
    station.picture = keepPicture(details.picture);
    station.tags = details.style.trimmed();
    station.folderId = folderOf(details.folderId);
    const qint64 id = m_library.addOwnStation(station);
    const auto kept = id != 0 ? m_library.station(id) : std::nullopt;
    return kept ? convert::toModel(*kept) : ui::model::Station{};
}

void LibraryAdapter::editStation(const ui::model::Station& station, const ui::model::StationDetails& details)
{
    const qint64 id = remember(station);
    if (id == 0) {
        return;
    }
    lib::Library::Edit edit;
    edit.name = details.name.trimmed();
    edit.tags = details.style.trimmed();
    edit.picture = keepPicture(details.picture);
    if (station.own) {
        edit.url = details.address.trimmed();
    }
    m_library.editStation(id, edit);
    if (m_library.isFavourite(id)) {
        m_library.setFolder(id, folderOf(details.folderId));
    }
}

void LibraryAdapter::setLoudness(const ui::model::Station& station, int percent)
{
    if (const qint64 id = remember(station); id != 0) {
        m_library.setLoudness(id, percent);
    }
}

void LibraryAdapter::removeStation(const ui::model::Station& station)
{
    const qint64 id = libraryId(station.id);
    if (id == 0) {
        return;
    }
    if (station.own) {
        m_library.removeOwnStation(id);
    } else {
        m_library.removeFavourite(id);
    }
}

ui::model::ImportRead LibraryAdapter::readImport(const QString& path, const QString& app)
{
    m_pending.clear();
    m_pendingBackup.clear();
    ui::model::ImportRead read;
    read.path = path;
    read.folderName = app.isEmpty() ? QFileInfo(path).completeBaseName() : app;
    lib::formats::ImportResult result;
    if (!app.isEmpty()) {
        result = lib::other_apps::read(lib::other_apps::Found{app, path, 0});
    } else {
        QFile file(path);
        const QByteArray head = file.open(QIODevice::ReadOnly) ? file.peek(kBackupPeek) : QByteArray();
        if (head.contains("\"radiobox-backup\"")) {
            m_pendingBackup = file.readAll();
            QJsonParseError error{};
            const QJsonObject root = QJsonDocument::fromJson(m_pendingBackup, &error).object();
            if (root.value(u"format"_s).toString() == u"radiobox-backup") {
                read.backup = true;
                return read;
            }
            m_pendingBackup.clear();
            if (error.error != QJsonParseError::NoError) {
                read.error = tr("This backup is damaged or cut short, so nothing can be restored from it.");
                return read;
            }
        }
        result = lib::formats::readFile(path);
    }
    if (!result.ok()) {
        read.error = result.error;
        return read;
    }
    m_pending = result.stations;
    read.stations = static_cast<int>(m_pending.size());
    read.skipped = result.skipped;
    for (const lib::formats::ImportedStation& station : std::as_const(m_pending)) {
        if (!station.folder.isEmpty() && !read.sourceFolders.contains(station.folder)) {
            read.sourceFolders << station.folder;
        }
    }
    const lib::importer::LookupAddress listedAt =
        [this](const QString& url) -> std::optional<services::catalogue::Station> {
        return m_catalogue.isReady() ? m_catalogue.reader().stationAt(url) : std::nullopt;
    };
    read.alreadyThere =
        m_library.isOpen() ? lib::importer::countAlreadyFavourite(m_library, m_pending, listedAt) : 0;
    return read;
}

ui::model::TransferResult LibraryAdapter::importRead(const QString& folderId, const QString& newFolder, bool check)
{
    ui::model::TransferResult result;
    if (!m_library.isOpen()) {
        result.error = tr("Your favourites could not be opened. Start Radiobox again.");
        return result;
    }
    if (!m_pendingBackup.isEmpty()) {
        const lib::backup::Restored restored = lib::backup::restore(m_library, m_pendingBackup, m_pictureFolder);
        m_pendingBackup.clear();
        if (!restored.ok) {
            result.error = restored.error;
            return result;
        }
        // The settings and the stations hidden from the list come back with the rest.
        if (m_settings != nullptr) {
            m_settings->imported(restored.extras.settings);
        }
        for (const QJsonValue& hidden : restored.extras.hiddenStations) {
            const QJsonObject station = hidden.toObject();
            if (!station.value(u"uuid"_s).toString().isEmpty()) {
                m_catalogue.hideStation(station.value(u"uuid"_s).toString(), station.value(u"name"_s).toString());
            }
        }
        m_library.announceRestore();
        result.count = restored.favourites;
        result.restored = true;
        result.songs = restored.songs;
        return result;
    }
    lib::importer::Options options;
    // The folders the file keeps its stations in, made here when missing.
    options.keepSourceFolders = folderId == ui::model::kSourceFolders;
    options.folderId = options.keepSourceFolders ? 0 : folderOf(folderId);
    if (options.folderId == 0 && !options.keepSourceFolders && !newFolder.trimmed().isEmpty()) {
        options.folderId = m_library.folderNamed(newFolder.trimmed());
    }
    options.lookup = [this](const QString& uuid) -> std::optional<services::catalogue::Station> {
        return m_catalogue.isReady() ? m_catalogue.reader().station(uuid) : std::nullopt;
    };
    options.lookupAddress = [this](const QString& url) -> std::optional<services::catalogue::Station> {
        return m_catalogue.isReady() ? m_catalogue.reader().stationAt(url) : std::nullopt;
    };
    const lib::importer::Summary summary = lib::importer::importStations(m_library, m_pending, options);
    m_pending.clear();
    result.count = summary.added;
    result.alreadyThere = summary.alreadyThere;
    result.folderId = options.folderId != 0 ? QString::number(options.folderId) : QString();
    if (check) {
        for (const qint64 id : summary.addedIds) {
            if (const auto kept = m_library.station(id); kept && !kept->url.isEmpty()) {
                m_toTry << kept->url;
                m_tryUuid.insert(kept->url, kept->uuid);
            }
        }
        if (!m_toTry.isEmpty()) {
            // A new import's check counts from the start, with what is still waiting.
            m_tryTotal = static_cast<int>(m_toTry.size());
            m_tryDone = 0;
            m_tryFailed = 0;
            Q_EMIT importCheckProgress(0, m_tryTotal, 0);
            m_tryer->check(m_toTry.takeFirst());
        }
    }
    return result;
}

namespace {

QString save(const QString& path, const QByteArray& bytes)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        return file.errorString();
    }
    return {};
}

} // namespace

ui::model::TransferResult LibraryAdapter::exportFavourites(const QString& folderId, ui::model::ExportFormat format,
                                                           const QString& path)
{
    ui::model::TransferResult result;
    if (!m_library.isOpen()) {
        result.error = tr("Your favourites could not be opened. Start Radiobox again.");
        return result;
    }
    const auto stations = lib::importer::favouritesForExport(m_library, folderOf(folderId));
    QByteArray bytes;
    switch (format) {
    case ui::model::ExportFormat::Opml:
        bytes = lib::formats::writeOpml(stations, QFileInfo(path).completeBaseName());
        break;
    case ui::model::ExportFormat::M3u:
        bytes = lib::formats::writeM3u(stations);
        break;
    case ui::model::ExportFormat::Json:
        bytes = lib::formats::writeJson(stations);
        break;
    }
    result.error = save(path, bytes);
    result.count = static_cast<int>(stations.size());
    result.folderId = folderId;
    return result;
}

ui::model::TransferResult LibraryAdapter::backUp(const QString& path)
{
    ui::model::TransferResult result;
    if (!m_library.isOpen()) {
        result.error = tr("Your favourites could not be opened. Start Radiobox again.");
        return result;
    }
    lib::backup::Extras extras;
    if (m_settings != nullptr) {
        m_settings->sync();
        extras.settings = m_settings->exported();
    }
    if (m_catalogue.isReady()) {
        for (const services::catalogue::HiddenStation& hidden : m_catalogue.reader().hidden()) {
            extras.hiddenStations.append(QJsonObject{{u"uuid"_s, hidden.uuid}, {u"name"_s, hidden.name}});
        }
    }
    result.error = save(path, lib::backup::make(m_library, extras, m_pictureFolder));
    result.count = m_library.favouriteCount();
    return result;
}

namespace {

QDateTime historyStart()
{
    return QDateTime::currentDateTimeUtc().addDays(-ui::model::kHistoryDays);
}

QString csvField(const QString& text)
{
    if (!text.contains(u',') && !text.contains(u'"') && !text.contains(u'\n')) {
        return text;
    }
    return u'"' + QString(text).replace(u"\""_s, u"\"\""_s) + u'"';
}

} // namespace

QString LibraryAdapter::coverFile(const ui::model::Song& song) const
{
    return services::SongArtwork::savedCover(m_coverFolder, services::SongInfo{.artist = song.artist, .title = song.title, .raw = {}});
}

QList<ui::model::SongPlay> LibraryAdapter::songPlays(const lib::Library& library, const QList<lib::SongPlay>& songs)
{
    QList<ui::model::SongPlay> out;
    QHash<qint64, ui::model::Station> stations;
    for (const lib::SongPlay& song : songs) {
        ui::model::SongPlay play;
        play.song = ui::model::Song{.artist = song.artist, .title = song.title, .coverFile = {}, .coverFrom = {}};
        if (song.stationId != 0 && !stations.contains(song.stationId)) {
            const auto kept = library.station(song.stationId);
            stations.insert(song.stationId, kept ? convert::toModel(*kept) : ui::model::Station{});
        }
        play.station = stations.value(song.stationId);
        if (!play.station.isValid()) {
            play.station.name = song.stationName;
        }
        play.playedAt = song.playedAt.toLocalTime();
        out << play;
    }
    return out;
}

LibraryAdapter::Played LibraryAdapter::readPlayed(const lib::Library& library)
{
    Played played;
    for (const lib::LibraryStation& s : library.history().recentStations(kRecentKept)) {
        played.recent << convert::toModel(s);
    }
    played.songs = songPlays(library, library.history().songs({}, historyStart(), kSongsKept));
    played.songCount = library.history().songCount({}, historyStart());
    played.stationCount = library.history().stationCount(historyStart());
    return played;
}

QList<ui::model::SongPlay> LibraryAdapter::songHistory(const QString& search, const QString& stationId) const
{
    if (search.isEmpty() && stationId.isEmpty() && m_played) {
        return m_played->songs;
    }
    if (!m_library.isOpen()) {
        return {};
    }
    return songPlays(m_library,
                     m_library.history().songs(search, historyStart(), kSongsKept, 0, historyStation(stationId)));
}

int LibraryAdapter::songHistoryCount(const QString& search, const QString& stationId) const
{
    if (search.isEmpty() && stationId.isEmpty() && m_played) {
        return m_played->songCount;
    }
    return m_library.isOpen() ? m_library.history().songCount(search, historyStart(), historyStation(stationId)) : 0;
}

qint64 LibraryAdapter::historyStation(const QString& stationId) const
{
    if (stationId.isEmpty()) {
        return 0;
    }
    // A station the library does not keep played nothing that is kept: no song matches it.
    const qint64 id = libraryId(stationId);
    return id != 0 ? id : -1;
}

QList<ui::model::StationPlay> LibraryAdapter::stationHistory(const QString& search) const
{
    QList<ui::model::StationPlay> out;
    if (!m_library.isOpen()) {
        return out;
    }
    for (const lib::StationPlay& play : m_library.history().stations(search, historyStart())) {
        out << ui::model::StationPlay{convert::toModel(play.station), play.startedAt.toLocalTime(), play.seconds};
    }
    return out;
}

int LibraryAdapter::stationHistoryCount() const
{
    return m_played ? m_played->stationCount : 0;
}

quint64 LibraryAdapter::requestHistoryDays(bool songs, const QString& search, const QString& stationId)
{
    const quint64 ticket = ++m_historyTicket;
    onReader([this, ticket, songs, search, since = historyStart(),
              station = historyStation(stationId)](const lib::Library& library) {
        const QList<qint64> times = songs ? library.history().songTimes(search, since, station)
                                          : library.history().stationTimes(search, since);
        QList<ui::model::HistoryDay> days;
        for (const qint64 at : times) {
            const QDate day = QDateTime::fromSecsSinceEpoch(at).date();
            if (days.isEmpty() || days.constLast().day != day) {
                days.append(ui::model::HistoryDay{day, 0});
            }
            ++days.last().count;
        }
        QMetaObject::invokeMethod(
            this, [this, ticket, days] { Q_EMIT historyDaysAnswered(ticket, days); }, Qt::QueuedConnection);
    });
    return ticket;
}

quint64 LibraryAdapter::requestHistoryPage(bool songs, const QString& search, int offset, int count,
                                           const QString& stationId)
{
    const quint64 ticket = ++m_historyTicket;
    onReader([this, ticket, songs, search, offset, count, since = historyStart(),
              station = historyStation(stationId)](const lib::Library& library) {
        QList<ui::model::SongPlay> songPage;
        QList<ui::model::StationPlay> stationPage;
        if (songs) {
            songPage = songPlays(library, library.history().songs(search, since, count, offset, station));
        } else {
            for (const lib::StationPlay& play : library.history().stations(search, since, count, offset)) {
                stationPage << ui::model::StationPlay{convert::toModel(play.station), play.startedAt.toLocalTime(),
                                                      play.seconds};
            }
        }
        QMetaObject::invokeMethod(
            this,
            [this, ticket, songPage, stationPage] { Q_EMIT historyPageAnswered(ticket, songPage, stationPage); },
            Qt::QueuedConnection);
    });
    return ticket;
}

void LibraryAdapter::clearSongHistory()
{
    if (m_library.isOpen()) {
        m_library.history().clearSongs();
    }
}

void LibraryAdapter::clearStationHistory()
{
    if (m_library.isOpen()) {
        m_library.history().clearStations();
    }
}

QByteArray LibraryAdapter::songsText(const QList<ui::model::SongPlay>& songs, bool csv)
{
    QString text = csv ? u"Played,Artist,Title,Station\n"_s : QString();
    for (const ui::model::SongPlay& play : songs) {
        const QString when = play.playedAt.toString(u"yyyy-MM-dd HH:mm"_s);
        if (csv) {
            text += QStringList{when, csvField(play.song.artist), csvField(play.song.title),
                                csvField(play.station.name)}
                        .join(u',') +
                    u'\n';
        } else {
            text += u"%1  %2  (%3)\n"_s.arg(when, play.song.line(), play.station.name);
        }
    }
    return text.toUtf8();
}

ui::model::TransferResult LibraryAdapter::exportSongs(const QString& path, bool csv, const QString& search,
                                                     const QString& stationId)
{
    // Every song the search finds, not only those read ahead.
    const QList<ui::model::SongPlay> songs =
        m_library.isOpen() ? songPlays(m_library, m_library.history().songs(search, historyStart(),
                                                                           std::numeric_limits<int>::max(), 0,
                                                                           historyStation(stationId)))
                           : QList<ui::model::SongPlay>();
    ui::model::TransferResult result;
    result.error = save(path, songsText(songs, csv));
    result.count = static_cast<int>(songs.size());
    return result;
}

Stations LibraryAdapter::recentlyPlayed(int count) const
{
    if (m_played && count <= kRecentKept) {
        return m_played->recent.mid(0, count);
    }
    Stations out;
    if (!m_library.isOpen() || m_readerContext != nullptr) {
        return out;
    }
    for (const lib::LibraryStation& s : m_library.history().recentStations(count)) {
        out << convert::toModel(s);
    }
    return out;
}

} // namespace radiobox::app
