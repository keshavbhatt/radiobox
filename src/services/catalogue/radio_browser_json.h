#pragma once

#include "services/catalogue/station.h"

#include <QByteArray>
#include <QByteArrayView>
#include <QJsonObject>
#include <QList>

/// radio-browser.info's JSON, read into Stations.
namespace radiobird::services::catalogue::radio_browser {

/// A station object of radio-browser's API (the /json/stations family).
[[nodiscard]] Station stationFromJson(const QJsonObject& object);
/// Every valid station of a JSON array of station objects.
[[nodiscard]] StationList stationsFromJson(const QByteArray& json);

/// Cuts a JSON array of objects into its objects as the bytes arrive, so the whole list (about
/// 80 MB) never has to be in memory at once. Only the object being read is kept.
class ArrayStream
{
public:
    /// Feeds the next bytes; complete objects can then be taken.
    void feed(QByteArrayView bytes);
    /// The objects completed so far, each a JSON object text, oldest first.
    [[nodiscard]] QList<QByteArray> takeObjects();
    /// True once the closing bracket of the array has been read.
    [[nodiscard]] bool isFinished() const { return m_finished; }
    /// True when the bytes are not an array of objects.
    [[nodiscard]] bool hasError() const { return m_error; }

private:
    QByteArray m_current;
    QList<QByteArray> m_ready;
    int m_depth = 0;
    bool m_started = false;
    bool m_inString = false;
    bool m_escape = false;
    bool m_finished = false;
    bool m_error = false;
};

} // namespace radiobird::services::catalogue::radio_browser
