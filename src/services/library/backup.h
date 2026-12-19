#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace radiobird::services::library {

class Library;

/// The full backup: one JSON file with the favourites, folders, own stations and the user's
/// changes to stations (with the pictures chosen for them), both histories, and what the app
/// hands over in BackupExtras. For another computer, or after a new install.
namespace backup {

inline constexpr int kFormatVersion = 1;

/// What the library does not keep itself; the app fills it in when backing up and applies it
/// when restoring.
struct Extras
{
    /// Every setting, as key and value (the app reads them from its settings file).
    QJsonObject settings;
    /// The player's equalizer presets, as the player stores them: opaque here. The player
    /// defines the bytes; the backup only carries them (base64 in the file).
    QByteArray equalizerPresets;
    /// The stations the user chose never to show: [{"uuid", "name"}] from the catalogue.
    QJsonArray hiddenStations;
};

/// The backup's text. Station pictures go in only from `pictureDir`, the library's own picture
/// folder, where a picture the user chooses is copied.
[[nodiscard]] QByteArray make(const Library& library, const Extras& extras, const QString& pictureDir);

struct Restored
{
    bool ok = false;
    QString error;
    Extras extras;
    int favourites = 0;
    int songs = 0;
};

/// Replaces what the library holds with the backup (in one transaction: nothing changes when
/// the file cannot be read). Pictures are written to `pictureDir`; a station keeps no picture
/// path the backup names, only one written there.
Restored restore(Library& library, const QByteArray& data, const QString& pictureDir);

} // namespace backup
} // namespace radiobird::services::library
