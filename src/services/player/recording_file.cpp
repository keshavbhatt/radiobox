#include "services/player/recording_file.h"

#include "services/player/player_logging.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLockFile>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QtEndian>

#include <array>

using namespace Qt::StringLiterals;

namespace radiobird::services {

namespace {

constexpr qsizetype kMaxNameLength = 120;
// File systems take 255 bytes a name; the rest is for " (incomplete)", " (2)" and the ending.
constexpr qsizetype kMaxNameBytes = 200;
// A recording still being written is touched at least this often.
constexpr qint64 kLiveWriteSeconds = 120;
constexpr qint64 kMaxTaggedFile = 512LL * 1024 * 1024;

void appendBe32(QByteArray& out, quint32 value)
{
    std::array<char, 4> bytes{};
    qToBigEndian(value, bytes.data());
    out.append(bytes.data(), 4);
}

/// ID3v2.3 text frame, UTF-16 with a byte order mark (encoding 1), which every player reads.
QByteArray id3Frame(const char* id, const QString& text)
{
    QByteArray body("\x01\xFF\xFE", 3);
    for (const QChar ch : text) {
        body.append(static_cast<char>(ch.unicode() & 0xFFU));
        body.append(static_cast<char>(ch.unicode() >> 8U));
    }
    QByteArray frame(id, 4);
    appendBe32(frame, quint32(body.size()));
    frame.append("\0\0", 2);
    return frame + body;
}

QByteArray syncsafe(quint32 value)
{
    QByteArray out(4, '\0');
    for (int i = 3; i >= 0; --i) {
        out[i] = static_cast<char>(value & 0x7FU);
        value >>= 7U;
    }
    return out;
}

/// The length of an ID3v2 tag at the start of the data, 0 when there is none.
qsizetype id3Length(const QByteArray& data)
{
    if (data.size() < 10 || !data.startsWith("ID3")) {
        return 0;
    }
    quint32 size = 0;
    for (int i = 6; i < 10; ++i) {
        size = (size << 7U) | (static_cast<quint8>(data.at(i)) & 0x7FU);
    }
    const bool footer = (static_cast<quint8>(data.at(5)) & 0x10U) != 0;
    return 10 + qsizetype(size) + (footer ? 10 : 0);
}

bool tagMp3(QByteArray& data, const RecordingInfo& info, const QByteArray& cover)
{
    QByteArray frames;
    if (!info.title.isEmpty()) {
        frames += id3Frame("TIT2", info.title);
    }
    if (!info.artist.isEmpty()) {
        frames += id3Frame("TPE1", info.artist);
    }
    if (!info.stationName.isEmpty()) {
        frames += id3Frame("TALB", info.stationName);
    }
    if (info.finishedAt.isValid()) {
        QByteArray year("\x00", 1);
        year += QByteArray::number(info.finishedAt.date().year());
        QByteArray frame("TYER", 4);
        appendBe32(frame, quint32(year.size()));
        frame.append("\0\0", 2);
        frames += frame + year;
    }
    if (const QByteArray type = recordingfile::imageType(cover); !type.isEmpty()) {
        // Latin-1 text, the MIME type, picture type 3 (front cover), an empty description.
        const QByteArray body = QByteArray("\x00", 1) + type + QByteArray("\x00\x03\x00", 3) + cover;
        QByteArray frame("APIC", 4);
        appendBe32(frame, quint32(body.size()));
        frame.append("\0\0", 2);
        frames += frame + body;
    }
    const QByteArray tag = QByteArray("ID3\x03\x00\x00", 6) + syncsafe(quint32(frames.size())) + frames;
    data = tag + data.mid(id3Length(data));
    return true;
}

QByteArray mp4Box(const char* type, const QByteArray& body)
{
    QByteArray box;
    appendBe32(box, quint32(body.size() + 8));
    box.append(type, 4);
    return box + body;
}

QByteArray mp4Text(const char* type, const QString& text)
{
    QByteArray data;
    appendBe32(data, 1); // UTF-8
    appendBe32(data, 0); // no locale
    data += text.toUtf8();
    return mp4Box(type, mp4Box("data", data));
}

/// Replaces the udta box of the moov at the end of the file with one carrying the tags.
bool tagM4a(QByteArray& data, const RecordingInfo& info, const QByteArray& cover)
{
    qsizetype at = 0;
    qsizetype moov = -1;
    while (at + 8 <= data.size()) {
        const quint32 size = qFromBigEndian<quint32>(data.constData() + at);
        if (size < 8 || at + qsizetype(size) > data.size()) {
            return false;
        }
        if (data.mid(at + 4, 4) == "moov") {
            moov = at;
        }
        at += size;
    }
    // Only an index at the very end can grow without moving the sound it points into.
    if (moov < 0 || moov + qsizetype(qFromBigEndian<quint32>(data.constData() + moov)) != data.size()) {
        return false;
    }
    QByteArray children;
    for (qsizetype child = moov + 8; child + 8 <= data.size();) {
        const quint32 size = qFromBigEndian<quint32>(data.constData() + child);
        if (size < 8) {
            return false;
        }
        if (data.mid(child + 4, 4) != "udta") {
            children += data.mid(child, size);
        }
        child += size;
    }
    QByteArray items;
    const auto add = [&items](const char* type, const QString& text) {
        if (!text.isEmpty()) {
            items += mp4Text(type, text);
        }
    };
    add("\xA9nam", info.title);
    add("\xA9" "ART", info.artist);
    add("\xA9" "alb", info.stationName);
    if (info.finishedAt.isValid()) {
        add("\xA9" "day", QString::number(info.finishedAt.date().year()));
    }
    if (const QByteArray type = recordingfile::imageType(cover); !type.isEmpty()) {
        // Data type 13 is JPEG, 14 PNG.
        QByteArray body;
        appendBe32(body, type == "image/png" ? 14 : 13);
        appendBe32(body, 0);
        items += mp4Box("covr", mp4Box("data", body + cover));
    }
    QByteArray handler(8, '\0');
    handler += "mdir";
    handler += "appl";
    handler += QByteArray(9, '\0');
    const QByteArray meta = mp4Box("meta", QByteArray(4, '\0') + mp4Box("hdlr", handler) + mp4Box("ilst", items));
    data = data.left(moov) + mp4Box("moov", children + mp4Box("udta", meta));
    return true;
}

} // namespace

QJsonObject RecordingInfo::toJson() const
{
    return QJsonObject{
        {u"path"_s, path},
        {u"stationId"_s, stationId},
        {u"station"_s, stationName},
        {u"artist"_s, artist},
        {u"title"_s, title},
        {u"seconds"_s, seconds},
        {u"bytes"_s, bytes},
        {u"finished"_s, finishedAt.toString(Qt::ISODateWithMs)},
        {u"complete"_s, complete},
        {u"whole"_s, whole},
    };
}

RecordingInfo RecordingInfo::fromJson(const QJsonObject& object)
{
    return RecordingInfo{
        .path = object.value(u"path").toString(),
        .stationId = object.value(u"stationId").toString(),
        .stationName = object.value(u"station").toString(),
        .artist = object.value(u"artist").toString(),
        .title = object.value(u"title").toString(),
        .seconds = object.value(u"seconds").toDouble(),
        .bytes = object.value(u"bytes").toInteger(),
        .finishedAt = QDateTime::fromString(object.value(u"finished").toString(), Qt::ISODate),
        .complete = object.value(u"complete").toBool(true),
        .whole = object.value(u"whole").toBool(false),
    };
}

QByteArray recordingfile::imageType(const QByteArray& data)
{
    if (data.startsWith("\xFF\xD8\xFF")) {
        return "image/jpeg";
    }
    if (data.startsWith("\x89PNG\r\n\x1A\n")) {
        return "image/png";
    }
    return {};
}

QString recordingfile::extensionFor(const QString& codec)
{
    const QString lower = codec.toLower();
    if (lower.startsWith(u"mp3")) {
        return u"mp3"_s;
    }
    if (lower.startsWith(u"aac")) {
        return u"m4a"_s;
    }
    if (lower == u"opus") {
        return u"opus"_s;
    }
    if (lower == u"vorbis") {
        return u"ogg"_s;
    }
    if (lower == u"flac") {
        return u"flac"_s;
    }
    return u"mka"_s;
}

QString recordingfile::safeName(const QString& text)
{
    // Marks that turn text right to left would make "song\u202Egpj.mp3" show as "song3pm.jpg".
    static constexpr QStringView kDirectionMarks = u"\u200E\u200F\u202A\u202B\u202C\u202D\u202E\u2066\u2067"
                                                   u"\u2068\u2069\u061C\uFEFF";
    QString out;
    out.reserve(text.size());
    for (const QChar ch : text) {
        if (kDirectionMarks.contains(ch)) {
            continue;
        }
        if (ch.category() == QChar::Other_Control || QStringView(u"/\\:*?\"<>|").contains(ch)) {
            out.append(u' ');
        } else {
            out.append(ch);
        }
    }
    out = out.simplified();
    while (!out.isEmpty() && (out.front() == u'.' || out.front() == u' ')) {
        out.remove(0, 1);
    }
    if (out.size() > kMaxNameLength) {
        out.truncate(kMaxNameLength);
        // Never end inside a surrogate pair.
        if (out.back().isHighSurrogate()) {
            out.chop(1);
        }
    }
    // Names in other scripts take two to four bytes a letter.
    while (out.toUtf8().size() > kMaxNameBytes) {
        out.chop(out.size() >= 2 && out.at(out.size() - 1).isLowSurrogate() ? 2 : 1);
    }
    while (!out.isEmpty() && (out.back() == u'.' || out.back() == u' ')) {
        out.chop(1);
    }
    static const QRegularExpression kReserved(u"^(?:CON|PRN|AUX|NUL|COM\\d|LPT\\d)(?:\\..*)?$"_s,
                                              QRegularExpression::CaseInsensitiveOption);
    if (kReserved.match(out).hasMatch()) {
        out.append(u'_');
    }
    return out.isEmpty() ? u"Recording"_s : out;
}

QString recordingfile::expand(const QString& pattern, const Fields& fields)
{
    const QDateTime when = fields.when.isValid() ? fields.when : QDateTime::currentDateTime();
    QStringList parts;
    for (const QString& part : pattern.split(u'/', Qt::SkipEmptyParts)) {
        QString text = part;
        text.replace(u"{artist}"_s, QString(fields.artist).replace(u'/', u' '));
        text.replace(u"{title}"_s, QString(fields.title).replace(u'/', u' '));
        text.replace(u"{station}"_s, QString(fields.station).replace(u'/', u' '));
        text.replace(u"{date}"_s, when.toString(u"yyyy-MM-dd"_s));
        text.replace(u"{time}"_s, when.toString(u"HH-mm"_s));
        // A separator left with nothing on one side goes: " - Title" -> "Title".
        static const QRegularExpression kDangling(u"^\\s*[-\u2013,]\\s*|\\s*[-\u2013,]\\s*$"_s);
        static const QRegularExpression kDouble(u"\\s+-\\s+-\\s+"_s);
        text.replace(kDouble, u" - "_s);
        text.remove(kDangling);
        if (!text.trimmed().isEmpty()) {
            parts.append(safeName(text));
        }
    }
    if (parts.isEmpty()) {
        parts.append(safeName(fields.station + u' ' + when.toString(u"yyyy-MM-dd HH-mm"_s)));
    }
    return parts.join(u'/');
}

QString recordingfile::uniquePath(const QString& folder, const QString& relative, const QString& extension)
{
    const QString base = QDir(folder).filePath(relative);
    QString path = base + u'.' + extension;
    for (int n = 2; QFileInfo::exists(path); ++n) {
        path = base + u" ("_s + QString::number(n) + u")."_s + extension;
    }
    return path;
}

QString recordingfile::runToken()
{
    static const QString token = QString::number(QRandomGenerator::system()->generate64(), 16);
    return token;
}

QString recordingfile::tempPath(const QString& folder, int counter, const QString& extension)
{
    return QDir(folder).filePath(u".radiobird-recording-"_s + runToken() + u'-' + QString::number(counter) + u'.' +
                                 extension);
}

QString recordingfile::runLockPath(const QString& folder, const QString& token)
{
    return QDir(folder).filePath(u".radiobird-recording-"_s + token + u".lock"_s);
}

QList<RecordingInfo> recordingfile::recoverLeftovers(const QString& folder)
{
    QList<RecordingInfo> found;
    static const QRegularExpression kLeftover(u"^\\.radiobird-recording-([0-9a-z]+)-\\d+\\.(\\w+)$"_s);
    static const QRegularExpression kLock(u"^\\.radiobird-recording-([0-9a-z]+)\\.lock$"_s);
    const QDir dir(folder);
    const QFileInfoList files =
        dir.entryInfoList({u".radiobird-recording-*"_s}, QDir::Files | QDir::Hidden | QDir::NoSymLinks);
    // The runs whose files these are: one still holding its lock is writing them now (another
    // profile, another Radiobird); the lock of a run that ended goes too.
    QHash<QString, bool> ended;
    const auto runEnded = [&ended, &folder](const QString& token) {
        if (const auto it = ended.constFind(token); it != ended.cend()) {
            return it.value();
        }
        bool over = false;
        if (token != runToken()) {
            QLockFile lock(runLockPath(folder, token));
            over = lock.tryLock(0);
            if (over) {
                lock.unlock();
            }
        }
        ended.insert(token, over);
        return over;
    };
    for (const QFileInfo& file : files) {
        if (const QRegularExpressionMatch lock = kLock.match(file.fileName()); lock.hasMatch()) {
            (void)runEnded(lock.captured(1));
            continue;
        }
        const QRegularExpressionMatch match = kLeftover.match(file.fileName());
        if (!match.hasMatch() || !runEnded(match.captured(1)) ||
            file.lastModified().secsTo(QDateTime::currentDateTime()) < kLiveWriteSeconds) {
            continue;
        }
        if (file.size() == 0) {
            QFile::remove(file.absoluteFilePath());
            continue;
        }
        const QDateTime when = file.lastModified();
        const QString path = uniquePath(folder, safeName(u"Recording cut off "_s + when.toString(u"yyyy-MM-dd HH-mm"_s)),
                                        match.captured(2));
        if (!QFile::rename(file.absoluteFilePath(), path)) {
            qCWarning(lcRecorder) << "cannot name the recording left behind" << file.absoluteFilePath();
            continue;
        }
        qCInfo(lcRecorder) << "a recording left behind is now" << path;
        found.append(RecordingInfo{.path = path,
                                   .stationId = {},
                                   .stationName = {},
                                   .artist = {},
                                   .title = QFileInfo(path).completeBaseName(),
                                   .seconds = 0.0,
                                   .bytes = QFileInfo(path).size(),
                                   .finishedAt = when,
                                   .complete = false,
                                   .whole = true});
    }
    return found;
}

bool recordingfile::writeTags(const QString& path, const RecordingInfo& info, const QByteArray& cover)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix != u"mp3" && suffix != u"m4a") {
        return false;
    }
    QFile in(path);
    if (in.size() > kMaxTaggedFile || !in.open(QIODevice::ReadOnly)) {
        return false;
    }
    QByteArray data = in.readAll();
    in.close();
    const bool tagged = suffix == u"mp3" ? tagMp3(data, info, cover) : tagM4a(data, info, cover);
    if (!tagged) {
        qCDebug(lcRecorder) << "no tags written to" << path;
        return false;
    }
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size() || !out.commit()) {
        qCWarning(lcRecorder) << "cannot write tags to" << path << out.errorString();
        return false;
    }
    return true;
}

} // namespace radiobird::services
