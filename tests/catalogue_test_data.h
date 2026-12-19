#pragma once

// Made-up stations for the catalogue tests: a list as large as radio-browser's, the same every
// run.

#include "services/catalogue/station.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <array>
#include <cstdint>

namespace testdata {

using radiobird::services::catalogue::Station;
using radiobird::services::catalogue::StationList;
using namespace Qt::StringLiterals;

class Random
{
public:
    explicit Random(std::uint32_t seed)
        : m_state(seed)
    {}
    std::uint32_t next()
    {
        m_state ^= m_state << 13;
        m_state ^= m_state >> 17;
        m_state ^= m_state << 5;
        return m_state;
    }
    qsizetype below(qsizetype n) { return static_cast<qsizetype>(next() % static_cast<std::uint32_t>(n)); }

private:
    std::uint32_t m_state;
};

inline Station station(const QString& uuid, const QString& name, const QString& country = u"Germany"_s,
                       const QString& code = u"DE"_s, const QString& tags = {}, int clicks = 0)
{
    Station s;
    s.uuid = uuid;
    s.name = name;
    s.url = u"https://stream.example/"_s + uuid;
    s.country = country;
    s.countryCode = code;
    s.tags = tags;
    s.codec = u"MP3"_s;
    s.bitrate = 128;
    s.clickCount = clicks;
    s.language = u"german"_s;
    return s;
}

/// `count` stations with names, tags and places mixed from small word lists, popularity falling
/// off like the real list's.
inline StationList generated(int count)
{
    static const std::array kFirst{u"Radio"_s,    u"Jazz"_s,  u"Classic"_s, u"Rock"_s,
                                   u"Smooth"_s,   u"Deep"_s,  u"Sunrise"_s, u"Desi"_s,
                                   u"Nordic"_s,   u"City"_s,  u"Lofi"_s,    u"Café"_s,
                                   u"Paradise"_s, u"Metro"_s, u"Blue"_s,    u"Golden"_s};
    static const std::array kSecond{u"FM"_s,     u"Lounge"_s,   u"Hits"_s,    u"Wave"_s,   u"Beats"_s,
                                    u"Nights"_s, u"Station"_s,  u"Express"_s, u"Garden"_s, u"Harbour"_s,
                                    u"Club"_s,   u"Junction"_s, u"Bay"_s,     u"Cellar"_s};
    static const std::array kPlaces{std::pair{u"Germany"_s, u"DE"_s},
                                    std::pair{u"India"_s, u"IN"_s},
                                    std::pair{u"France"_s, u"FR"_s},
                                    std::pair{u"Japan"_s, u"JP"_s},
                                    std::pair{u"The United States Of America"_s, u"US"_s},
                                    std::pair{u"Brazil"_s, u"BR"_s},
                                    std::pair{u"Spain"_s, u"ES"_s}};
    static const std::array kTags{u"pop"_s,  u"rock"_s,       u"jazz"_s,  u"news"_s,   u"classical"_s,
                                  u"talk"_s, u"electronic"_s, u"hindi"_s, u"oldies"_s, u"chillout"_s};
    static const std::array kLanguages{u"german"_s,  u"hindi"_s,      u"french"_s, u"japanese"_s,
                                       u"english"_s, u"portuguese"_s, u"spanish"_s};
    static const std::array kCodecs{u"MP3"_s, u"AAC"_s, u"AAC+"_s, u"OGG"_s, u"FLAC"_s};
    static const std::array kBitrates{64, 96, 128, 192, 256, 320};
    Random random(20261219U);
    StationList list;
    list.reserve(count);
    for (int i = 0; i < count; ++i) {
        const auto place = kPlaces[static_cast<std::size_t>(random.below(kPlaces.size()))];
        Station s;
        s.uuid = u"gen-%1"_s.arg(i);
        s.name = kFirst[static_cast<std::size_t>(random.below(kFirst.size()))] + u' ' +
                 kSecond[static_cast<std::size_t>(random.below(kSecond.size()))] + u' ' + QString::number(i);
        s.url = u"https://stream%1.example/live"_s.arg(i);
        s.country = place.first;
        s.countryCode = place.second;
        s.tags = kTags[static_cast<std::size_t>(random.below(kTags.size()))] + u',' +
                 kTags[static_cast<std::size_t>(random.below(kTags.size()))];
        s.language = kLanguages[static_cast<std::size_t>(random.below(kLanguages.size()))];
        s.codec = kCodecs[static_cast<std::size_t>(random.below(kCodecs.size()))];
        s.bitrate = kBitrates[static_cast<std::size_t>(random.below(kBitrates.size()))];
        s.clickCount = static_cast<int>(100000 / (1 + random.below(5000)));
        s.votes = static_cast<int>(random.below(1000));
        s.lastChange = 1700000000 + random.below(50000000);
        list.append(s);
    }
    return list;
}

} // namespace testdata
