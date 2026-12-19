#pragma once

#include "ui/model/sources.h"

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
    [[nodiscard]] bool isFavourite(const QString& stationId) const override;
    void setFavourite(const ui::model::Station& station, bool favourite) override;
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
};

} // namespace radiobird::app
