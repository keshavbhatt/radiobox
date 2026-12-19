#pragma once

#include "services/catalogue/station.h"
#include "services/library/library_types.h"
#include "ui/model/station.h"

#include <QString>

/// How the services' stations become the stations the interface shows.
namespace radiobox::app::convert {

/// The id the interface knows a library station by when it has no directory id: "lib:<id>".
[[nodiscard]] QString ownId(qint64 libraryId);
/// The library id inside an ownId(), or 0 for a directory id.
[[nodiscard]] qint64 libraryIdOf(const QString& stationId);

/// "India" for "IN", in the user's language; `listed` when the code is unknown.
[[nodiscard]] QString countryName(const QString& code, const QString& listed = {});
/// The two-letter code of a country named as countryName() names it; empty when none is.
[[nodiscard]] QString countryCode(const QString& name);
/// "Swing, Jazz" from "swing,jazz,big band": the first two styles, each with a capital.
/// `ownPlaces`: the station's state and country, never a style.
[[nodiscard]] QString styleLine(const QString& tags, const QStringList& ownPlaces = {});
/// True for a tag that names how the station sends its sound, not what it plays: "hls",
/// "m3u8", "aac", "mp3", "128k", "320kbps", "stereo". Such tags are not shown as styles.
[[nodiscard]] bool isFormatTag(const QString& tag);
/// "Jazz" from "jazz", "Hip hop" from "hip hop".
[[nodiscard]] QString capitalised(const QString& word);
/// The stream format as people know it: "AAC" for "AAC+", "Opus" for "OPUS"; empty when unknown.
[[nodiscard]] QString codecName(const QString& codec);

[[nodiscard]] ui::model::Station toModel(const services::catalogue::Station& station);
[[nodiscard]] ui::model::Station toModel(const services::library::LibraryStation& station);

} // namespace radiobox::app::convert
