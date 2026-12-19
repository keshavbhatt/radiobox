#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QMetaType>
#include <QString>

namespace radiobird::services {

/// One finished recording, as the Recordings view lists it.
struct RecordingInfo
{
    QString path;
    QString stationId;
    QString stationName;
    QString artist;
    QString title;
    double seconds = 0.0;
    qint64 bytes = 0;
    QDateTime finishedAt;
    /// False for a song joined after its start or cut off by Stop.
    bool complete = true;
    /// True for a whole recording, false for one song.
    bool whole = false;

    [[nodiscard]] QJsonObject toJson() const;
    [[nodiscard]] static RecordingInfo fromJson(const QJsonObject& object);
    friend bool operator==(const RecordingInfo&, const RecordingInfo&) = default;
};

/// What a recording file is called and what is written into it.
namespace recordingfile {

/// The file extension for a codec as mpv names it: mp3, m4a (AAC in an MP4 box, not
/// re-encoded), opus, ogg, flac; mka for anything else.
[[nodiscard]] QString extensionFor(const QString& codec);

/// A name every desktop system accepts: no / \ : * ? " < > | or control characters, no
/// leading or trailing dots or spaces, not a reserved Windows device name, at most 120
/// characters. Never empty.
[[nodiscard]] QString safeName(const QString& text);

/// The fields a name pattern can use.
struct Fields
{
    QString artist;
    QString title;
    QString station;
    QDateTime when;
};

/// A relative path from a pattern: {artist}, {title}, {station}, {date} (2026-12-19) and
/// {time} (21-37); a "/" makes folders. A missing field takes its separator with it:
/// "{artist} - {title}" with no artist is the title alone. Each part is a safeName().
[[nodiscard]] QString expand(const QString& pattern, const Fields& fields);

/// A word made at random once per run: the names of a run's unfinished files carry it, not the
/// process id, which in a Flatpak is the same at every run.
[[nodiscard]] QString runToken();
/// The file a recording is written to until it is done and named: hidden, in `folder`, with
/// this run's token.
[[nodiscard]] QString tempPath(const QString& folder, int counter, const QString& extension);
/// The lock a run holds in `folder` while it writes files there (QLockFile).
[[nodiscard]] QString runLockPath(const QString& folder, const QString& token);

/// The files of recordings a Radiobird left unfinished in `folder` (it crashed, was killed, the
/// power went), named "Recording cut off <date> <time>" so the listener finds them, and returned
/// for the list. Files of a run that still holds its lock, or of this run, are left alone.
[[nodiscard]] QList<RecordingInfo> recoverLeftovers(const QString& folder);

/// folder/relative.extension, or with " (2)", " (3)" ... added when that file exists.
[[nodiscard]] QString uniquePath(const QString& folder, const QString& relative, const QString& extension);

/// image/jpeg or image/png from a picture's first bytes; empty for anything else.
[[nodiscard]] QByteArray imageType(const QByteArray& data);

/// Title, artist, album (the station) and year written into the file. MP3 gets an ID3v2.3
/// tag in place of the muxer's; M4A gets iTunes-style tags when its index is at the end, as
/// mpv writes it. Other kinds are left as they are. False when nothing was written.
/// A cover (JPEG or PNG bytes) is embedded as the front cover when given.
bool writeTags(const QString& path, const RecordingInfo& info, const QByteArray& cover = {});

} // namespace recordingfile

} // namespace radiobird::services

Q_DECLARE_METATYPE(radiobird::services::RecordingInfo)
