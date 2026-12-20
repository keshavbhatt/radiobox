#include "services/library/importer.h"

#include "core/db/connection.h"
#include "services/library/library.h"
#include "services/library/logging.h"

#include <QHash>
#include <QSet>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace radiobox::services::library::importer {

namespace {

QString addressKey(const QString& url)
{
    QString key = url.trimmed().toLower();
    while (key.endsWith(u'/')) {
        key.chop(1);
    }
    return key;
}

struct Known
{
    QSet<QString> uuids;
    QSet<QString> addresses;

    explicit Known(const Library& library)
    {
        for (const LibraryStation& s : library.favourites()) {
            if (!s.uuid.isEmpty()) {
                uuids.insert(s.uuid);
            }
            addresses.insert(addressKey(s.url));
        }
    }
    [[nodiscard]] bool has(const formats::ImportedStation& s) const
    {
        return (!s.uuid.isEmpty() && uuids.contains(s.uuid)) ||
               (!s.url.isEmpty() && addresses.contains(addressKey(s.url)));
    }
    void add(const QString& uuid, const QString& url)
    {
        if (!uuid.isEmpty()) {
            uuids.insert(uuid);
        }
        addresses.insert(addressKey(url));
    }
};

catalogue::Station asStation(const formats::ImportedStation& s)
{
    catalogue::Station c;
    c.uuid = s.uuid;
    c.name = s.name;
    c.url = s.url;
    c.homepage = s.homepage;
    c.favicon = s.favicon;
    c.tags = s.tags;
    c.country = s.country;
    c.countryCode = s.countryCode;
    c.language = s.language;
    c.codec = s.codec;
    c.bitrate = s.bitrate;
    return c;
}

} // namespace

int countAlreadyFavourite(const Library& library, const QList<formats::ImportedStation>& stations,
                          const LookupAddress& lookupAddress)
{
    const Known known(library);
    return static_cast<int>(std::count_if(
        stations.cbegin(), stations.cend(), [&known, &lookupAddress](const formats::ImportedStation& s) {
            if (known.has(s)) {
                return true;
            }
            if (!s.uuid.isEmpty() || s.url.isEmpty() || !lookupAddress) {
                return false;
            }
            const auto listed = lookupAddress(s.url);
            return listed && known.uuids.contains(listed->uuid);
        }));
}

Summary importStations(Library& library, const QList<formats::ImportedStation>& stations,
                       const Options& options)
{
    Summary summary;
    Known known(library);
    QHash<QString, qint64> folders;
    // All of it or nothing: a import cut off half way (the app killed, the power gone) leaves no half.
    core::db::Transaction transaction(library.connection());
    for (const formats::ImportedStation& imported : stations) {
        if (known.has(imported)) {
            ++summary.alreadyThere;
            continue;
        }
        qint64 folder = options.folderId;
        if (options.keepSourceFolders && !imported.folder.isEmpty()) {
            auto it = folders.find(imported.folder);
            if (it == folders.end()) {
                it = folders.insert(imported.folder, library.folderNamed(imported.folder));
            }
            folder = *it;
        }
        std::optional<catalogue::Station> fromDirectory;
        if (!imported.uuid.isEmpty() && options.lookup) {
            fromDirectory = options.lookup(imported.uuid);
        } else if (imported.uuid.isEmpty() && !imported.url.isEmpty() && options.lookupAddress) {
            // An address the list knows is that station: its picture, place and styles come with it.
            fromDirectory = options.lookupAddress(imported.url);
            if (fromDirectory && known.uuids.contains(fromDirectory->uuid)) {
                ++summary.alreadyThere;
                continue;
            }
        }
        qint64 id = 0;
        if (fromDirectory) {
            id = library.addFavourite(*fromDirectory, folder);
            // Found by its address: the name in the file is the one the user knows it by (the
            // list's own may be anything, even a code), so it stays, as the user's edit.
            if (id != 0 && imported.uuid.isEmpty() && !imported.name.trimmed().isEmpty() &&
                imported.name.trimmed() != fromDirectory->name.trimmed()) {
                library.keepNameGiven(id, imported.name);
            }
        } else if (!imported.uuid.isEmpty() && !imported.url.isEmpty()) {
            id = library.addFavourite(asStation(imported), folder);
        } else if (!imported.url.isEmpty()) {
            id = library.addOwnStation(Library::NewStation{.name = imported.name,
                                                           .url = imported.url,
                                                           .picture = {},
                                                           .tags = imported.tags,
                                                           .folderId = folder});
        }
        if (id == 0) {
            ++summary.unusable;
            continue;
        }
        if (imported.pinned) {
            library.setPinned(id, true);
        }
        known.add(fromDirectory ? fromDirectory->uuid : imported.uuid,
                  fromDirectory ? fromDirectory->playUrl() : imported.url);
        summary.addedIds.append(id);
        ++summary.added;
    }
    if (!transaction.commit()) {
        qCWarning(lcImport) << "the import could not be saved; nothing was added";
        return Summary{.added = 0, .alreadyThere = summary.alreadyThere, .unusable = summary.unusable + summary.added,
                       .addedIds = {}};
    }
    // What was told inside the transaction was read before it was saved: once more, now.
    Q_EMIT library.foldersChanged();
    Q_EMIT library.favouritesChanged();
    qCInfo(lcImport) << "imported" << summary.added << "stations," << summary.alreadyThere << "already there,"
                     << summary.unusable << "unusable";
    return summary;
}

QList<formats::ExportedStation> favouritesForExport(const Library& library, qint64 folderId)
{
    QHash<qint64, QString> names;
    for (const Folder& f : library.folders()) {
        names.insert(f.id, f.name);
    }
    QList<formats::ExportedStation> result;
    for (const LibraryStation& s : library.favourites(folderId)) {
        result.append(formats::ExportedStation{.station = s, .folder = names.value(s.folderId)});
    }
    return result;
}

} // namespace radiobox::services::library::importer
