#include "app/adapters/library_adapter.h"

#include "app/adapters/convert.h"
#include "services/catalogue/catalogue.h"
#include "services/library/history.h"
#include "services/library/library.h"

namespace radiobird::app {

namespace lib = services::library;
using ui::model::Stations;

LibraryAdapter::LibraryAdapter(lib::Library& library, services::catalogue::Catalogue& catalogue, QObject* parent)
    : ui::model::Library(parent)
    , m_library(library)
    , m_catalogue(catalogue)
{
    connect(&m_library, &lib::Library::favouritesChanged, this, [this] {
        readFavourites();
        Q_EMIT favouritesChanged();
    });
    if (m_library.isOpen()) {
        connect(&m_library.history(), &lib::History::stationsChanged, this, &LibraryAdapter::historyChanged);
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

Stations LibraryAdapter::favourites() const
{
    Stations out;
    if (!m_library.isOpen()) {
        return out;
    }
    for (const lib::LibraryStation& s : m_library.favourites()) {
        out << convert::toModel(s);
    }
    return out;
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
