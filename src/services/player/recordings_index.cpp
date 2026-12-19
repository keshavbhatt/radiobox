#include "services/player/recordings_index.h"

#include "core/app_paths.h"
#include "services/player/player_logging.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

using namespace Qt::StringLiterals;

namespace radiobird::services {

RecordingsIndex::RecordingsIndex(const QString& file, QObject* parent)
    : QObject(parent)
    , m_file(file.isEmpty() ? QDir(core::paths::dataDir()).filePath(u"recordings.json"_s) : file)
{
    load();
}

RecordingsIndex::~RecordingsIndex() = default;

qint64 RecordingsIndex::totalBytes() const
{
    qint64 total = 0;
    for (const RecordingInfo& info : m_recordings) {
        total += info.bytes;
    }
    return total;
}

void RecordingsIndex::load()
{
    m_recordings.clear();
    m_away.clear();
    QFile file(m_file);
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonArray list = QJsonDocument::fromJson(file.readAll()).object().value(u"recordings").toArray();
        for (const QJsonValue& value : list) {
            RecordingInfo info = RecordingInfo::fromJson(value.toObject());
            if (info.path.isEmpty()) {
                continue;
            }
            if (QFileInfo::exists(info.path)) {
                m_recordings.append(info);
            } else if (!QFileInfo(info.path).dir().exists()) {
                // On a disk that is not plugged in now: kept for when it is.
                m_away.append(info);
            }
        }
    }
    Q_EMIT changed();
}

void RecordingsIndex::add(const RecordingInfo& info)
{
    m_recordings.prepend(info);
    save();
    Q_EMIT changed();
}

bool RecordingsIndex::remove(const QString& path, bool deleteFile)
{
    if (m_recordings.removeIf([&path](const RecordingInfo& info) { return info.path == path; }) == 0) {
        return false;
    }
    // Only ever to the bin: a file the bin refuses stays where it is.
    if (deleteFile && QFileInfo::exists(path) && !QFile::moveToTrash(path)) {
        qCWarning(lcRecorder) << "the bin refused" << path << "so it stays";
    }
    save();
    Q_EMIT changed();
    return true;
}

void RecordingsIndex::save() const
{
    QJsonArray list;
    for (const RecordingInfo& info : m_recordings) {
        list.append(info.toJson());
    }
    for (const RecordingInfo& info : m_away) {
        list.append(info.toJson());
    }
    QDir().mkpath(QFileInfo(m_file).absolutePath());
    QSaveFile file(m_file);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(QJsonDocument(QJsonObject{{u"version"_s, 1}, {u"recordings"_s, list}}).toJson()) < 0 ||
        !file.commit()) {
        qCWarning(lcRecorder) << "cannot save the recordings list" << m_file << file.errorString();
    }
}

} // namespace radiobird::services
