#pragma once

#include "services/library/station_formats.h"

#include <QList>
#include <QString>

/// The stations other radio apps keep on this computer, read where their formats are known:
///
/// - Shortwave (GNOME): SQLite `shortwave.db` (5.x) or `Shortwave.db` (before), table `library`
///   (uuid, is_local, data: radio-browser's station as JSON). It has no export of its own.
/// - Tuner: `starred.json` (format "2.0": {"stations": [...]}) or `favorites.json` (1.x: an
///   array), in the folder of its app id, com.github.louis77.tuner or io.github.tuner_labs.tuner.
/// - Olivia: SQLite `storeDatabase/hjkfdsll/hjkfdsll.db`, table `radio_favourite` (channelId,
///   url, title, lang, country); its ids are its own, not radio-browser's.
///
/// Each is looked for in the data folder of a plain install, of the Flatpak and of the Snap.
/// Their files are copied before reading, so the other app is never touched.
namespace radiobird::services::library::other_apps {

struct Found
{
    QString app;  ///< "Shortwave", "Tuner", "Olivia"
    QString path; ///< the file found
    int stations = 0;
};

/// Every app found, with the number of stations it keeps. `home` and `dataHome` default to the
/// user's (tests point them elsewhere).
[[nodiscard]] QList<Found> find(const QString& home = {}, const QString& dataHome = {});
/// The places looked in for one app, most likely first.
[[nodiscard]] QStringList candidates(const QString& app, const QString& home = {},
                                     const QString& dataHome = {});

[[nodiscard]] formats::ImportResult readShortwave(const QString& path);
[[nodiscard]] formats::ImportResult readTuner(const QString& path);
[[nodiscard]] formats::ImportResult readOlivia(const QString& path);
/// By the app's name, as find() reports it.
[[nodiscard]] formats::ImportResult read(const Found& found);

} // namespace radiobird::services::library::other_apps
