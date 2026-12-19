#pragma once

#include "services/catalogue/catalogue_reader.h"

#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace radiobox::app::choice_lists {

/// One choice made of the list's keys that mean the same ("hip hop", "hiphop", "hip-hop music"),
/// with the stations of all of them.
struct Group
{
    QString key;      ///< folded, what a search names it by
    QString label;    ///< as shown
    QStringList keys; ///< the list's keys it stands for
    int count = 0;
};

/// The most styles offered, and the fewest stations a style needs to be one.
inline constexpr int kMostStyles = 300;
inline constexpr int kLeastStationsForStyle = 20;
inline constexpr int kLeastStationsForLanguage = 3;
/// In a smaller list a style needs fewer: one station for each this many in the list.
inline constexpr int kStationsPerLeast = 3000;

/// Every place a tag or a language may name instead of a style or a language: the countries of
/// the world by their names and codes, the regions of the world, the states and cities the
/// stations give.
[[nodiscard]] QSet<QString> placeNames(const QList<services::catalogue::Facet>& countries,
                                       const QStringList& states);

/// The styles among the stations' tags, most used first: places, languages (those named by
/// `least` stations or more), the words every station uses ("music", "radio", "fm"), station and
/// network names and rare tags left out, and spellings of one style made one.
[[nodiscard]] QList<Group> styles(const QList<services::catalogue::Facet>& tags,
                                  const QList<services::catalogue::Facet>& languages,
                                  const QSet<QString>& places, int least = kLeastStationsForStyle,
                                  int most = kMostStyles);

/// Whether one of a station's tags names what it plays, by the rules styles() keeps to, with the
/// places every list knows (the countries, the regions, the cities of the time zones) and the
/// languages of the world. A station's own cards and Now playing leave the others out.
/// `ownPlaces` adds the station's own state and country, which no list of the world has.
[[nodiscard]] bool isStationStyle(const QString& tag, const QStringList& ownPlaces = {});

/// The languages, most used first: spellings and local names of one language made one, places
/// and tags that are not a language left out.
[[nodiscard]] QList<Group> languages(const QList<services::catalogue::Facet>& languages,
                                     const QSet<QString>& places, int least = kLeastStationsForLanguage);

} // namespace radiobox::app::choice_lists
