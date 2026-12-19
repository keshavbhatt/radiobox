#include "services/library/library_types.h"

namespace radiobird::services::library {

LibraryStation LibraryStation::fromCatalogue(const catalogue::Station& s)
{
    LibraryStation l;
    l.uuid = s.uuid;
    l.name = s.name;
    l.url = s.playUrl();
    l.homepage = s.homepage;
    l.favicon = s.favicon;
    l.tags = s.tags;
    l.country = s.country;
    l.countryCode = s.countryCode;
    l.language = s.language;
    l.codec = s.codec;
    l.bitrate = s.bitrate;
    return l;
}

catalogue::Station LibraryStation::toStation() const
{
    catalogue::Station s;
    s.uuid = uuid;
    s.name = name;
    s.url = url;
    s.homepage = homepage;
    s.favicon = favicon;
    s.tags = tags;
    s.country = country;
    s.countryCode = countryCode;
    s.language = language;
    s.codec = codec;
    s.bitrate = bitrate;
    return s;
}

} // namespace radiobird::services::library
