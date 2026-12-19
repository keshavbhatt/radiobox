#include "services/catalogue/radio_browser_json.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QTimeZone>

using namespace Qt::StringLiterals;

namespace radiobird::services::catalogue::radio_browser {

namespace {

qint64 secondsOf(const QJsonObject& o)
{
    QDateTime when = QDateTime::fromString(o.value(u"lastchangetime_iso8601"_s).toString(), Qt::ISODate);
    if (!when.isValid()) {
        when = QDateTime::fromString(o.value(u"lastchangetime"_s).toString(), u"yyyy-MM-dd HH:mm:ss"_s);
        when.setTimeZone(QTimeZone::UTC);
    }
    return when.isValid() ? when.toSecsSinceEpoch() : 0;
}

QString textOf(const QJsonObject& o, QStringView key)
{
    // Some listings carry tabs and line breaks in their names.
    return o.value(key).toString().simplified();
}

} // namespace

Station stationFromJson(const QJsonObject& o)
{
    Station s;
    s.uuid = o.value(u"stationuuid"_s).toString();
    s.name = textOf(o, u"name");
    s.url = o.value(u"url"_s).toString().trimmed();
    s.urlResolved = o.value(u"url_resolved"_s).toString().trimmed();
    s.homepage = o.value(u"homepage"_s).toString().trimmed();
    s.favicon = o.value(u"favicon"_s).toString().trimmed();
    s.tags = textOf(o, u"tags");
    s.country = textOf(o, u"country");
    s.countryCode = o.value(u"countrycode"_s).toString().trimmed().toUpper();
    s.state = textOf(o, u"state");
    s.language = textOf(o, u"language");
    s.languageCodes = textOf(o, u"languagecodes");
    s.codec = o.value(u"codec"_s).toString().trimmed().toUpper();
    s.bitrate = o.value(u"bitrate"_s).toInt();
    s.hls = o.value(u"hls"_s).toInt() != 0 || o.value(u"hls"_s).toBool();
    s.votes = o.value(u"votes"_s).toInt();
    s.clickCount = o.value(u"clickcount"_s).toInt();
    s.clickTrend = o.value(u"clicktrend"_s).toInt();
    s.lastChange = secondsOf(o);
    const QJsonValue lat = o.value(u"geo_lat"_s);
    const QJsonValue lon = o.value(u"geo_long"_s);
    s.hasGeo = lat.isDouble() && lon.isDouble();
    s.geoLat = lat.toDouble();
    s.geoLong = lon.toDouble();
    return s;
}

StationList stationsFromJson(const QByteArray& json)
{
    StationList result;
    const QJsonArray array = QJsonDocument::fromJson(json).array();
    for (const QJsonValue& v : array) {
        Station s = stationFromJson(v.toObject());
        if (s.isValid()) {
            result.append(std::move(s));
        }
    }
    return result;
}

void ArrayStream::feed(QByteArrayView bytes)
{
    for (const char c : bytes) {
        if (m_error || m_finished) {
            return;
        }
        if (!m_started) {
            if (c == '[') {
                m_started = true;
            } else if (c != ' ' && c != '\n' && c != '\r' && c != '\t' && c != '\xef' && c != '\xbb' &&
                       c != '\xbf') {
                m_error = true;
            }
            continue;
        }
        if (m_depth == 0) {
            if (c == '{') {
                m_depth = 1;
                m_current.append(c);
            } else if (c == ']') {
                m_finished = true;
            } else if (c != ',' && c != ' ' && c != '\n' && c != '\r' && c != '\t') {
                m_error = true;
            }
            continue;
        }
        m_current.append(c);
        if (m_current.size() > kLargestObject) {
            fail();
            return;
        }
        if (m_inString) {
            if (m_escape) {
                m_escape = false;
            } else if (c == '\\') {
                m_escape = true;
            } else if (c == '"') {
                m_inString = false;
            }
            continue;
        }
        if (c == '"') {
            m_inString = true;
        } else if (c == '{' || c == '[') {
            ++m_depth;
        } else if (c == '}' || c == ']') {
            if (--m_depth == 0) {
                if (++m_objects > kMostObjects) {
                    fail();
                    return;
                }
                m_ready.append(m_current);
                m_current.clear();
            }
        }
    }
}

void ArrayStream::fail()
{
    m_error = true;
    m_current = QByteArray();
    m_ready.clear();
}

QList<QByteArray> ArrayStream::takeObjects()
{
    return std::exchange(m_ready, {});
}

} // namespace radiobird::services::catalogue::radio_browser
