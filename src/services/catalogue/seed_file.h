#pragma once

#include "services/catalogue/station.h"

#include <QString>

#include <functional>

/// The station list that ships with the app, so the first start has every station at once,
/// without the internet. Made by scripts/fetch-stations.py: radio-browser's list as UTF-8 lines
/// of tab-separated fields, the most played first, compressed the way qCompress() does it (a
/// 4-byte big-endian length, then a zlib stream).
///
///   #radiobird-seed<TAB>1<TAB><fetched at, seconds since the epoch, UTC><TAB><stations>
///   stationuuid<TAB>name<TAB>url ...   (the column names, in any order)
///   <one station per line>
namespace radiobird::services::catalogue::seed {

inline constexpr int kFormatVersion = 1;

struct Info
{
    qint64 fetchedAt = 0;
    int stations = 0;
};

/// Reads the file and hands the stations over in batches of up to `batchSize`; a handler that
/// returns false stops the reading. False when the file is missing or not a seed of this format.
bool read(const QString& path, int batchSize, const std::function<bool(const StationList&)>& handler,
          Info* info = nullptr);

/// The seed the app ships with: next to the program in a build, in the data folder of an
/// installed app; empty when there is none. RADIOBIRD_SEED names another file.
[[nodiscard]] QString bundledPath();

} // namespace radiobird::services::catalogue::seed
