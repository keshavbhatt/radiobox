#pragma once

#include <QString>

#include <vector>

/// Duplicate listings merged into one station (radio-browser lists many stations several times).
/// Two listings are one station when they have the same name and the same stream, or the same
/// name in the same country. Names compare folded (case, accents and punctuation do not count).
/// The most played listing of a group is the one shown; the others are its other streams.
namespace radiobird::services::catalogue::dedupe {

struct Listing
{
    qint64 id = 0;
    QString nameKey;
    QString countryCode;
    QString streamKey;
    double popularity = 0.0;
};

struct Group
{
    qint64 id = 0;      ///< the listing
    qint64 groupId = 0; ///< the id of the listing shown for its group
    bool primary = true;
    int otherStreams = 0; ///< on the primary: the others in its group
};

/// One entry per listing that is in a group of two or more; a listing alone is its own group
/// and is left out.
[[nodiscard]] std::vector<Group> groups(const std::vector<Listing>& listings);

} // namespace radiobird::services::catalogue::dedupe
