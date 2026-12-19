#include "app/adapters/library_adapter.h"

#include "app/adapters/address_checker.h"
#include "app/adapters/convert.h"
#include "services/catalogue/catalogue.h"
#include "services/library/history.h"
#include "services/library/backup.h"
#include "services/library/importer.h"
#include "services/library/library.h"
#include "services/library/other_apps.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace radiobird::app {

namespace lib = services::library;
using namespace Qt::StringLiterals;
using ui::model::Stations;

LibraryAdapter::LibraryAdapter(lib::Library& library, services::catalogue::Catalogue& catalogue, QObject* parent)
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
        if (!m_toTry.isEmpty()) {
            m_tryer->check(m_toTry.takeFirst());
        }
    });
    connect(m_checker, &AddressChecker::checked, this, &LibraryAdapter::addressChecked);
    connect(&m_library, &lib::Library::favouritesChanged, this, [this] {
        readFavourites();
        Q_EMIT favouritesChanged();
        Q_EMIT foldersChanged();
    });
    connect(&m_library, &lib::Library::foldersChanged, this, &LibraryAdapter::foldersChanged);
    connect(&m_library, &lib::Library::stationChanged, this, &LibraryAdapter::favouritesChanged);
    if (m_library.isOpen()) {
        connect(&m_library.history(), &lib::History::stationsChanged, this, &LibraryAdapter::historyChanged);
        connect(&m_library.history(), &lib::History::songsChanged, this, &LibraryAdapter::historyChanged);
    }
    readFavourites();
}

LibraryAdapter::~LibraryAdapter() = default;

void LibraryAdapter::readFavourites()
{
    m_favouriteIds.clear();
    if (!m_library.isOpen()) {
        return;
    }
    for (const lib::LibraryStation& s : m_library.favourites()) {
        m_favouriteIds.insert(convert::toModel(s).id);
    }
}

namespace {

/// How much of a file is read to tell a backup from a list of stations.
constexpr qint64 kBackupPeek = 512;

qint64 folderOf(const QString& folderId)
{
    return folderId.isEmpty() ? 0 : folderId.toLongLong();
}

} // namespace

Stations LibraryAdapter::favourites() const
{
    return favouritesIn({});
}

Stations LibraryAdapter::favouritesIn(const QString& folderId) const
{
    Stations out;
    if (!m_library.isOpen()) {
        return out;
    }
    for (const lib::LibraryStation& s : m_library.favourites(folderOf(folderId))) {
        out << convert::toModel(s);
    }
    return out;
}

int LibraryAdapter::favouriteCount(const QString& folderId) const
{
    return m_library.isOpen() ? m_library.favouriteCount(folderOf(folderId)) : 0;
}

void LibraryAdapter::undoRemove(const ui::model::Station& station)
{
    if (const qint64 id = libraryId(station.id); id != 0) {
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
    QList<ui::model::Folder> out;
    if (!m_library.isOpen()) {
        return out;
    }
    for (const lib::Folder& f : m_library.folders()) {
        out << ui::model::Folder{QString::number(f.id), f.name, f.stations};
    }
    return out;
}

QString LibraryAdapter::addFolder(const QString& name)
{
    if (!m_library.isOpen()) {
        return {};
    }
    const qint64 id = m_library.addFolder(name);
    return id != 0 ? QString::number(id) : QString();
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
    if (favourite) {
        if (const qint64 id = remember(station); id != 0) {
            m_library.addFavourite(id);
        }
    } else if (const qint64 id = libraryId(station.id); id != 0) {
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

ui::model::Station LibraryAdapter::addStation(const ui::model::StationDetails& details)
{
    if (!m_library.isOpen()) {
        return {};
    }
    lib::Library::NewStation station;
    station.name = details.name.trimmed();
    station.url = details.address.trimmed();
    station.picture = details.picture;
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
    edit.picture = details.picture;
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

QList<ui::model::ImportSource> LibraryAdapter::importSources() const
{
    QList<ui::model::ImportSource> out;
    for (const lib::other_apps::Found& found : lib::other_apps::find()) {
        out << ui::model::ImportSource{found.app, found.path, found.stations};
    }
    return out;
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
        if (head.contains("\"radiobird-backup\"")) {
            m_pendingBackup = file.readAll();
            const QJsonObject root = QJsonDocument::fromJson(m_pendingBackup).object();
            if (root.value(u"format"_s).toString() == u"radiobird-backup") {
                read.backup = true;
                return read;
            }
            m_pendingBackup.clear();
        }
        result = lib::formats::readFile(path);
    }
    if (!result.ok()) {
        read.error = result.error;
        return read;
    }
    m_pending = result.stations;
    read.stations = static_cast<int>(m_pending.size());
    read.alreadyThere = m_library.isOpen() ? lib::importer::countAlreadyFavourite(m_library, m_pending) : 0;
    return read;
}

ui::model::TransferResult LibraryAdapter::importRead(const QString& folderId, const QString& newFolder, bool check)
{
    ui::model::TransferResult result;
    if (!m_library.isOpen()) {
        result.error = tr("The library could not be opened.");
        return result;
    }
    if (!m_pendingBackup.isEmpty()) {
        const lib::backup::Restored restored = lib::backup::restore(m_library, m_pendingBackup, m_pictureFolder);
        m_pendingBackup.clear();
        if (!restored.ok) {
            result.error = restored.error;
            return result;
        }
        m_library.announceRestore();
        result.count = restored.favourites;
        return result;
    }
    lib::importer::Options options;
    options.folderId = folderOf(folderId);
    if (options.folderId == 0 && !newFolder.trimmed().isEmpty()) {
        options.folderId = m_library.folderNamed(newFolder.trimmed());
    }
    options.lookup = [this](const QString& uuid) -> std::optional<services::catalogue::Station> {
        return m_catalogue.isReady() ? m_catalogue.reader().station(uuid) : std::nullopt;
    };
    const lib::importer::Summary summary = lib::importer::importStations(m_library, m_pending, options);
    m_pending.clear();
    result.count = summary.added;
    result.folderId = options.folderId != 0 ? QString::number(options.folderId) : QString();
    if (check) {
        for (const qint64 id : summary.addedIds) {
            if (const auto kept = m_library.station(id); kept && !kept->url.isEmpty()) {
                m_toTry << kept->url;
                m_tryUuid.insert(kept->url, kept->uuid);
            }
        }
        if (!m_toTry.isEmpty()) {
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
        result.error = tr("The library could not be opened.");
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
        result.error = tr("The library could not be opened.");
        return result;
    }
    result.error = save(path, lib::backup::make(m_library, {}));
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

QList<ui::model::SongPlay> LibraryAdapter::songHistory(const QString& search) const
{
    QList<ui::model::SongPlay> out;
    if (!m_library.isOpen()) {
        return out;
    }
    QHash<qint64, ui::model::Station> stations;
    for (const lib::SongPlay& song : m_library.history().songs(search, historyStart())) {
        ui::model::SongPlay play;
        play.song = ui::model::Song{.artist = song.artist, .title = song.title, .coverFile = {}};
        if (song.stationId != 0 && !stations.contains(song.stationId)) {
            const auto kept = m_library.station(song.stationId);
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

int LibraryAdapter::songHistoryCount(const QString& search) const
{
    return m_library.isOpen() ? m_library.history().songCount(search, historyStart()) : 0;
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
    QSet<qint64> seen;
    if (m_library.isOpen()) {
        for (const lib::StationPlay& play : m_library.history().stations({}, historyStart())) {
            seen.insert(play.station.id);
        }
    }
    return static_cast<int>(seen.size());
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

ui::model::TransferResult LibraryAdapter::exportSongs(const QString& path, bool csv)
{
    const QList<ui::model::SongPlay> songs = songHistory();
    ui::model::TransferResult result;
    result.error = save(path, songsText(songs, csv));
    result.count = static_cast<int>(songs.size());
    return result;
}

Stations LibraryAdapter::recentlyPlayed(int count) const
{
    Stations out;
    if (!m_library.isOpen()) {
        return out;
    }
    for (const lib::LibraryStation& s : m_library.history().recentStations(count)) {
        out << convert::toModel(s);
    }
    return out;
}

} // namespace radiobird::app
