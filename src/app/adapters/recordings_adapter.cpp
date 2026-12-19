#include "app/adapters/recordings_adapter.h"

#include "app/adapters/player_adapter.h"
#include "core/settings/settings.h"
#include "services/player/recording_file.h"
#include "services/player/recordings_index.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace radiobird::app {

RecordingsAdapter::RecordingsAdapter(services::RecordingsIndex& index, const core::Settings& settings,
                                     QObject* parent)
    : Recordings(parent)
    , m_index(index)
    , m_settings(settings)
{
    connect(&m_index, &services::RecordingsIndex::changed, this, [this] {
        m_sorted.reset();
        Q_EMIT changed();
    });
}

RecordingsAdapter::~RecordingsAdapter() = default;

ui::model::Recording RecordingsAdapter::toModel(const services::RecordingInfo& info)
{
    ui::model::Recording out;
    out.path = info.path;
    out.station.id = info.stationId;
    out.station.name = info.stationName;
    out.seconds = static_cast<int>(std::lround(info.seconds));
    out.bytes = info.bytes;
    out.finishedAt = info.finishedAt.toLocalTime();
    out.whole = info.whole;
    return out;
}

QList<ui::model::Recording> RecordingsAdapter::recordings() const
{
    if (m_sorted) {
        return *m_sorted;
    }
    QList<ui::model::Recording> out;
    for (const services::RecordingInfo& info : m_index.recordings()) {
        out << toModel(info);
    }
    std::stable_sort(out.begin(), out.end(), [](const ui::model::Recording& a, const ui::model::Recording& b) {
        return a.finishedAt > b.finishedAt;
    });
    m_sorted = out;
    return out;
}

qint64 RecordingsAdapter::totalBytes() const
{
    return m_index.totalBytes();
}

QString RecordingsAdapter::folder() const
{
    return recordingFolder(m_settings);
}

bool RecordingsAdapter::remove(const QString& path)
{
    const auto& list = m_index.recordings();
    const auto it = std::find_if(list.cbegin(), list.cend(),
                                 [&path](const services::RecordingInfo& info) { return info.path == path; });
    if (it == list.cend()) {
        return false;
    }
    Removed removed{{}, it->toJson()};
    // Only to the bin: a file that cannot go there stays where it is.
    if (QFileInfo::exists(path) && !QFile::moveToTrash(path, &removed.inBin)) {
        return false;
    }
    m_index.remove(path, false);
    m_removed << removed;
    return true;
}

bool RecordingsAdapter::undoRemove()
{
    if (m_removed.isEmpty()) {
        return false;
    }
    const Removed removed = m_removed.takeLast();
    const services::RecordingInfo info = services::RecordingInfo::fromJson(removed.info);
    if (!removed.inBin.isEmpty()) {
        if (!QFile::rename(removed.inBin, info.path)) {
            return false;
        }
        // A freedesktop bin keeps a note beside each file; it goes with the file.
        const QFileInfo inBin(removed.inBin);
        if (inBin.dir().dirName() == u"files") {
            QFile::remove(QDir(inBin.dir().absoluteFilePath(u"../info"_s)).filePath(inBin.fileName() + u".trashinfo"));
        }
    }
    m_index.add(info);
    return true;
}

} // namespace radiobird::app
