#pragma once

#include "services/catalogue/station.h"

#include <QDateTime>
#include <QString>
#include <QStringList>

namespace radiobird::core::db {
class Connection;
}

namespace radiobird::services::catalogue {

/// After how many failed plays, the last within kHealthMemoryDays, a station is "not answering
/// lately"; after failures on how many different days it is left out where dead stations are
/// hidden. A successful play forgets the failures.
inline constexpr int kNotAnsweringFailures = 2;
inline constexpr int kHideAfterFailedDays = 3;
inline constexpr int kHealthMemoryDays = 30;

/// Everything that changes the catalogue database, on one open connection (see schema::open).
/// Synchronous: Catalogue runs it on its own thread.
class CatalogueWriter
{
public:
    explicit CatalogueWriter(const core::db::Connection& connection);

    /// A full list: staged in batches, then put in place of the stations in one transaction, so
    /// a list that fails halfway never shows.
    bool beginStage();
    bool stage(const StationList& batch);
    [[nodiscard]] int stagedCount() const { return m_staged; }
    /// Replaces the stations with the staged list: duplicates grouped, counts and the
    /// full-text index rebuilt. `source` is recorded ("seed" or "refresh").
    bool commitStage(const QString& source, const QDateTime& when);
    void abortStage();

    struct MergeResult
    {
        QStringList added; ///< stations new to the list, in the order given
        int updated = 0;   ///< stations already known, now changed to what was given
        bool ok = true;
    };
    /// Stations from a live answer of the directory, added or updated in place.
    MergeResult merge(const StationList& stations);

    void recordFailure(const QString& uuid, const QDateTime& when);
    void recordSuccess(const QString& uuid);

    /// "Never show this station", and its undoing.
    bool setHidden(const QString& uuid, const QString& name, bool hidden, const QDateTime& when);

    bool setMeta(QStringView key, const QString& value);

private:
    bool insertStation(QStringView table, const Station& station, QStringView conflict = {});
    bool insertLists(const Station& station, qint64 stationId);
    bool groupAll();
    bool groupOne(qint64 id, const Station& station, bool* primary);
    bool rebuildFacets();
    void endStage();
    [[nodiscard]] QString stagePath() const;

    const core::db::Connection& m_connection;
    bool m_fullText = false;
    int m_staged = 0;
};

} // namespace radiobird::services::catalogue
