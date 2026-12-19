#pragma once

#include "services/player/recording_file.h"

#include <QList>
#include <QObject>
#include <QString>

namespace radiobird::services {

/// The list of recordings the Recordings view shows, newest first, kept in a small JSON file
/// beside the app's data (recordings.json). Files the listener deleted or moved by hand drop
/// out when the list is next loaded.
class RecordingsIndex : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(RecordingsIndex)

public:
    /// The list in this file; the app's data folder when empty.
    explicit RecordingsIndex(const QString& file = {}, QObject* parent = nullptr);
    ~RecordingsIndex() override;

    [[nodiscard]] const QList<RecordingInfo>& recordings() const { return m_recordings; }
    [[nodiscard]] qint64 totalBytes() const;
    [[nodiscard]] QString fileName() const { return m_file; }

    void load();
    void add(const RecordingInfo& info);
    /// Takes the recording off the list and, with deleteFile, moves its file to the trash (a
    /// file the trash refuses stays). False when it was not on the list.
    bool remove(const QString& path, bool deleteFile);

Q_SIGNALS:
    void changed();

private:
    void save() const;

    QString m_file;
    QList<RecordingInfo> m_recordings;
    /// Recordings on a disk that is not there now (unplugged): not shown, still kept in the file.
    QList<RecordingInfo> m_away;
};

} // namespace radiobird::services
