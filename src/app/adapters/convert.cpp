#include "app/adapters/convert.h"

#include "app/adapters/choice_lists.h"

#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

using namespace Qt::StringLiterals;

namespace radiobox::app::convert {

namespace {

constexpr int kStylesShown = 2;
constexpr QStringView kOwnPrefix = u"lib:";

} // namespace

QString ownId(qint64 libraryId)
{
    return kOwnPrefix + QString::number(libraryId);
}

qint64 libraryIdOf(const QString& stationId)
{
    if (!stationId.startsWith(kOwnPrefix)) {
        return 0;
    }
    return stationId.mid(kOwnPrefix.size()).toLongLong();
}

QString countryName(const QString& code, const QString& listed)
{
    const QLocale::Territory territory = QLocale::codeToTerritory(code);
    if (code.isEmpty() || territory == QLocale::AnyTerritory) {
        return listed.trimmed();
    }
    return QLocale::territoryToString(territory);
}

QString countryCode(const QString& name)
{
    // Made once, by whichever thread asks first.
    static const QHash<QString, QString> codes = [] {
        QHash<QString, QString> made;
        for (int t = QLocale::AnyTerritory + 1; t <= QLocale::LastTerritory; ++t) {
            const auto territory = static_cast<QLocale::Territory>(t);
            const QString code = QLocale::territoryToCode(territory);
            if (code.size() == 2) {
                made.insert(QLocale::territoryToString(territory), code);
            }
        }
        return made;
    }();
    return codes.value(name);
}

QString capitalised(const QString& word)
{
    QString out = word.trimmed();
    if (!out.isEmpty()) {
        out[0] = out.at(0).toUpper();
    }
    return out;
}

bool isFormatTag(const QString& tag)
{
    static const QSet<QString> formats{
        u"aac"_s,   u"aac+"_s,   u"aacplus"_s, u"he-aac"_s, u"mp3"_s,    u"ogg"_s,     u"opus"_s,
        u"flac"_s,  u"vorbis"_s, u"hls"_s,     u"m3u"_s,    u"m3u8"_s,   u"pls"_s,     u"icecast"_s,
        u"shoutcast"_s, u"stream"_s, u"streaming"_s, u"stereo"_s, u"mono"_s, u"hd"_s, u"hq"_s,
        u"lossless"_s, u"hi-fi"_s, u"hifi"_s, u"http"_s, u"https"_s, u"low bitrate"_s, u"high quality"_s};
    // "128k", "320kbps", "64 kbps", "128 kbit/s"
    static const QRegularExpression rate(u"^\\d+\\s*(k|kb|kbps|kbit|kbit/s|kbits|kb/s)$"_s);
    const QString key = tag.trimmed().toLower();
    return formats.contains(key) || rate.match(key).hasMatch();
}

QString styleLine(const QString& tags, const QStringList& ownPlaces)
{
    QStringList out;
    for (const QString& tag : tags.split(u',', Qt::SkipEmptyParts)) {
        const QString style = capitalised(tag);
        if (style.isEmpty() || isFormatTag(style) || !choice_lists::isStationStyle(style, ownPlaces) ||
            out.contains(style, Qt::CaseInsensitive)) {
            continue;
        }
        out << style;
        if (out.size() == kStylesShown) {
            break;
        }
    }
    return out.join(u", "_s);
}

QString codecName(const QString& codec)
{
    // "AAC,H.264": the sound's format, before the picture's.
    const QString upper = codec.section(u',', 0, 0).trimmed().toUpper();
    if (upper.isEmpty() || upper == u"UNKNOWN") {
        return {};
    }
    if (upper.startsWith(u"AAC")) {
        return u"AAC"_s;
    }
    if (upper == u"OPUS") {
        return u"Opus"_s;
    }
    if (upper == u"OGG" || upper == u"VORBIS") {
        return u"Vorbis"_s;
    }
    return upper;
}

ui::model::Station toModel(const services::catalogue::Station& s)
{
    ui::model::Station out;
    out.id = s.uuid;
    out.name = s.name.trimmed();
    out.country = countryName(s.countryCode, s.country);
    out.styles = styleLine(s.tags, {s.state, s.country, out.country});
    out.codec = codecName(s.codec);
    out.bitrate = s.bitrate;
    out.answering = !s.notAnswering;
    out.logoAddress = s.favicon;
    out.address = s.url;
    out.homepage = s.homepage;
    return out;
}

ui::model::Station toModel(const services::library::LibraryStation& s)
{
    ui::model::Station out;
    out.id = s.uuid.isEmpty() ? ownId(s.id) : s.uuid;
    out.name = s.name.trimmed();
    out.country = countryName(s.countryCode, s.country);
    // A station the user added shows the style as they typed it.
    out.styles = s.own ? s.tags.simplified() : styleLine(s.tags, {s.country, out.country});
    out.codec = codecName(s.codec);
    out.bitrate = s.bitrate;
    out.logoFile = s.picture;
    out.logoAddress = s.favicon;
    out.pinned = s.pinned;
    out.address = s.url;
    out.homepage = s.homepage;
    out.own = s.own;
    out.folderId = s.folderId != 0 ? QString::number(s.folderId) : QString();
    out.loudness = s.loudness;
    return out;
}

} // namespace radiobox::app::convert
