#include "services/player/song_artwork.h"

#include "services/plain_request.h"
#include "services/player/player_logging.h"
#include "services/player/recording_file.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QThreadPool>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace radiobox::services {

namespace {

constexpr int kMusicBrainzGapMs = 1100;
constexpr int kTimeoutMs = 15000;
constexpr qsizetype kMaxImage = 4 * 1024 * 1024;

/// Covers saved more than kCacheDays ago go, then the oldest until the folder holds kCacheBytes.
void trimCache(const QString& folder)
{
    const QFileInfoList files =
        QDir(folder).entryInfoList({u"*.jpg"_s, u"*.png"_s}, QDir::Files | QDir::NoSymLinks, QDir::Time | QDir::Reversed);
    const QDateTime oldest = QDateTime::currentDateTime().addDays(-SongArtwork::kCacheDays);
    qint64 total = 0;
    for (const QFileInfo& file : files) {
        total += file.size();
    }
    for (const QFileInfo& file : files) {
        if (total <= SongArtwork::kCacheBytes && file.lastModified() >= oldest) {
            continue;
        }
        if (QFile::remove(file.absoluteFilePath())) {
            total -= file.size();
        }
    }
}

QString quoted(const QString& text)
{
    QString out = text;
    out.replace(u'\\', u"\\\\"_s);
    out.replace(u'"', u"\\\""_s);
    return u'"' + out + u'"';
}

/// Lower is better: official albums and singles first.
int rank(const QJsonObject& release)
{
    const QJsonObject group = release.value(u"release-group").toObject();
    const QString type = group.value(u"primary-type").toString();
    const bool plain = group.value(u"secondary-types").toArray().isEmpty();
    const bool official = release.value(u"status").toString() == u"Official";
    int score = 0;
    if (type != u"Album" && type != u"Single" && type != u"EP") {
        score += 4;
    }
    if (!plain) {
        score += 2;
    }
    if (!official) {
        score += 1;
    }
    return score;
}

/// For comparing names: case, accents, words in brackets, "feat." and what follows, and
/// punctuation set aside.
QString plainName(const QString& text)
{
    QString out = text.normalized(QString::NormalizationForm_KD).toCaseFolded();
    out.removeIf([](QChar c) { return c.category() == QChar::Mark_NonSpacing; });
    static const QRegularExpression brackets(u"\\([^)]*\\)|\\[[^\\]]*\\]"_s);
    static const QRegularExpression featuring(u"\\b(feat|ft|featuring)\\b.*$"_s);
    out.remove(brackets);
    out.remove(featuring);
    out.replace(u'&', u" and "_s);
    for (QChar& c : out) {
        if (!c.isLetterOrNumber()) {
            c = u' ';
        }
    }
    return out.simplified();
}

/// Alike, or the longer going on after the shorter as whole words.
bool sameName(const QString& ours, const QString& theirs, bool mayGoOn)
{
    const QString a = plainName(ours);
    const QString b = plainName(theirs);
    if (a.isEmpty() || b.isEmpty()) {
        return false;
    }
    if (a == b) {
        return true;
    }
    return mayGoOn && a.size() >= 4 && b.startsWith(a + u' ');
}

SongArtwork::Art noCover(const SongInfo& song)
{
    SongArtwork::Art art;
    art.song = song;
    return art;
}

} // namespace

SongArtwork::SongArtwork(QNetworkAccessManager* network, QObject* parent)
    : QObject(parent)
    , m_network(network != nullptr ? network : new QNetworkAccessManager(this))
    , m_musicBrainz(u"https://musicbrainz.org"_s)
    , m_coverArt(u"https://coverartarchive.org"_s)
    , m_iTunes(u"https://itunes.apple.com"_s)
    , m_deezer(u"https://api.deezer.com"_s)
{
    qRegisterMetaType<Art>();
    m_wait.setSingleShot(true);
    connect(&m_wait, &QTimer::timeout, this, &SongArtwork::askMusicBrainz);
}

SongArtwork::~SongArtwork()
{
    if (QNetworkReply* reply = m_reply.data(); reply != nullptr) {
        // Its finished() must not reach an object half gone.
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

void SongArtwork::setServers(const QUrl& musicBrainz, const QUrl& coverArt, const QUrl& iTunes, const QUrl& deezer)
{
    m_musicBrainz = musicBrainz;
    m_coverArt = coverArt;
    m_iTunes = iTunes;
    m_deezer = deezer;
}

bool SongArtwork::sameSong(const SongInfo& song, const QString& artist, const QString& title)
{
    // Several artists may be named in another order or with fewer of them: the first one
    // named must be there.
    const bool artistAlike = sameName(song.artist, artist, false) ||
                             sameName(song.artist.section(u',', 0, 0), artist, true) ||
                             sameName(artist, song.artist, true);
    return artistAlike && (sameName(song.title, title, true) || sameName(title, song.title, true));
}

QUrl SongArtwork::iTunesCover(const QByteArray& json, const SongInfo& song)
{
    const QJsonArray results = QJsonDocument::fromJson(json).object().value(u"results").toArray();
    for (const QJsonValue& value : results) {
        const QJsonObject result = value.toObject();
        QString art = result.value(u"artworkUrl100").toString();
        if (art.isEmpty() || !sameSong(song, result.value(u"artistName").toString(), result.value(u"trackName").toString())) {
            continue;
        }
        // The address names its size: the same picture comes larger.
        art.replace(u"/100x100bb."_s, u"/500x500bb."_s);
        return QUrl(art);
    }
    return {};
}

QUrl SongArtwork::deezerCover(const QByteArray& json, const SongInfo& song)
{
    const QJsonArray results = QJsonDocument::fromJson(json).object().value(u"data").toArray();
    for (const QJsonValue& value : results) {
        const QJsonObject result = value.toObject();
        const QString art = result.value(u"album").toObject().value(u"cover_big").toString();
        const QString artist = result.value(u"artist").toObject().value(u"name").toString();
        if (art.isEmpty() || !sameSong(song, artist, result.value(u"title").toString())) {
            continue;
        }
        return QUrl(art);
    }
    return {};
}

QString SongArtwork::keyOf(const SongInfo& song)
{
    return song.artist.simplified().toCaseFolded() + u'\n' + song.title.simplified().toCaseFolded();
}

QString SongArtwork::queryFor(const SongInfo& song)
{
    return u"recording:"_s + quoted(song.title.simplified()) + u" AND artist:"_s +
           quoted(song.artist.simplified());
}

QStringList SongArtwork::releaseGroups(const QByteArray& json, int limit)
{
    const QJsonArray recordings = QJsonDocument::fromJson(json).object().value(u"recordings").toArray();
    for (const QJsonValue& value : recordings) {
        const QJsonObject recording = value.toObject();
        if (recording.value(u"score").toInt() < kMinScore) {
            continue;
        }
        QList<QJsonObject> releases;
        for (const QJsonValue& release : recording.value(u"releases").toArray()) {
            releases.append(release.toObject());
        }
        std::ranges::stable_sort(releases, {}, rank);
        QStringList groups;
        for (const QJsonObject& release : std::as_const(releases)) {
            const QString id = release.value(u"release-group").toObject().value(u"id").toString();
            if (!id.isEmpty() && !groups.contains(id)) {
                groups.append(id);
            }
            if (groups.size() >= limit) {
                break;
            }
        }
        if (!groups.isEmpty()) {
            return groups;
        }
    }
    return {};
}

const SongArtwork::Art* SongArtwork::known(const SongInfo& song) const
{
    const auto it = m_known.constFind(keyOf(song));
    return it == m_known.cend() ? nullptr : &it.value();
}

void SongArtwork::lookUp(const SongInfo& song)
{
    if (song.artist.trimmed().isEmpty() || song.title.trimmed().isEmpty()) {
        QMetaObject::invokeMethod(this, [this, song] { Q_EMIT found(noCover(song)); }, Qt::QueuedConnection);
        return;
    }
    const QString key = keyOf(song);
    if (const Art* art = known(song); art != nullptr) {
        Art answer = *art;
        answer.song = song;
        answer.match = TitleOrder::Match::None;
        QMetaObject::invokeMethod(this, [this, answer] { Q_EMIT found(answer); }, Qt::QueuedConnection);
        return;
    }
    const auto same = [&key](const Job& job) { return job.key == key; };
    if ((m_busy && m_job.key == key) || std::ranges::any_of(m_queue, same)) {
        return;
    }
    Job job;
    job.song = song;
    job.key = key;
    m_queue.append(job);
    if (!m_busy) {
        next();
    }
}

void SongArtwork::cancelAll()
{
    m_queue.clear();
    m_wait.stop();
    if (QNetworkReply* reply = m_reply.data(); reply != nullptr) {
        m_reply.clear();
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    m_busy = false;
}

SongInfo SongArtwork::searched() const
{
    SongInfo song = m_job.song;
    if (m_job.plain) {
        song.title = songtitle::withoutVersion(song.title);
    }
    return song;
}

void SongArtwork::next()
{
    if (m_queue.isEmpty()) {
        m_busy = false;
        return;
    }
    m_busy = true;
    m_job = m_queue.takeFirst();
    const qint64 since = m_lastMusicBrainz.isValid() ? m_lastMusicBrainz.elapsed() : kMusicBrainzGapMs;
    m_wait.start(int(std::max<qint64>(0, kMusicBrainzGapMs - since)));
}

QNetworkReply* SongArtwork::get(const QUrl& url)
{
    QNetworkRequest request = plainRequest(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, m_userAgent);
    request.setRawHeader("Accept", "application/json, image/*");
    request.setTransferTimeout(kTimeoutMs);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    return m_network->get(request);
}

void SongArtwork::askMusicBrainz()
{
    QUrl url = m_musicBrainz;
    url.setPath(url.path() + u"/ws/2/recording"_s);
    const SongInfo asked = m_job.titleFirst ? songtitle::titleFirst(searched()) : searched();
    url.setQuery(u"query="_s + QString::fromLatin1(QUrl::toPercentEncoding(queryFor(asked))) +
                 u"&fmt=json&limit=5"_s);
    m_lastMusicBrainz.start();
    m_reply = get(url);
    connect(m_reply, &QNetworkReply::finished, this,
            [this, reply = m_reply.data()] { onMusicBrainz(reply); });
}

void SongArtwork::onMusicBrainz(QNetworkReply* reply)
{
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
        // A busy or unreachable server is no answer about the song: not remembered.
        qCDebug(lcPlayer) << "no cover search:" << reply->errorString();
        m_job.failed = true;
        askOthers();
        return;
    }
    m_job.groups = releaseGroups(reply->readAll());
    if (m_job.groups.isEmpty()) {
        // Once more with the title first, after the gap MusicBrainz asks for.
        if (const SongInfo turned = songtitle::titleFirst(searched());
            !m_job.titleFirst && SongArtwork::keyOf(turned) != SongArtwork::keyOf(searched())) {
            m_job.titleFirst = true;
            m_wait.start(kMusicBrainzGapMs);
            return;
        }
        askOthers();
        return;
    }
    m_job.match = m_job.titleFirst ? TitleOrder::Match::TitleFirst : TitleOrder::Match::AsSent;
    askCoverArt();
}

void SongArtwork::setCacheFolder(const QString& folder)
{
    m_folder = folder;
    if (!folder.isEmpty()) {
        QThreadPool::globalInstance()->start([folder] { trimCache(folder); });
    }
}

void SongArtwork::askCoverArt()
{
    QUrl url = m_coverArt;
    url.setPath(url.path() + u"/release-group/"_s + m_job.groups.takeFirst() + u"/front-500"_s);
    m_reply = get(url);
    connect(m_reply, &QNetworkReply::finished, this, [this, reply = m_reply.data()] { onCoverArt(reply); });
}

void SongArtwork::onCoverArt(QNetworkReply* reply)
{
    reply->deleteLater();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray data = reply->error() == QNetworkReply::NoError ? reply->read(kMaxImage) : QByteArray();
    const QByteArray type = recordingfile::imageType(data);
    if (type.isEmpty()) {
        if (!m_job.groups.isEmpty()) {
            askCoverArt();
            return;
        }
        // 404 for every group: the archive has no cover. Anything else may pass.
        m_job.failed = m_job.failed || status != 404;
        askOthers();
        return;
    }
    deliver(data, type, reply->url(), u"MusicBrainz"_s);
}

void SongArtwork::askOthers()
{
    m_job.others.clear();
    if (!m_iTunes.isEmpty()) {
        m_job.others << Source::ITunes;
    }
    if (!m_deezer.isEmpty()) {
        m_job.others << Source::Deezer;
    }
    askNextOther();
}

void SongArtwork::askNextOther()
{
    if (m_job.others.isEmpty()) {
        // Nothing for a remix or an edit: once more for the song itself, from the first source.
        if (!m_job.plain && songtitle::withoutVersion(m_job.song.title) != m_job.song.title) {
            m_job.plain = true;
            m_job.titleFirst = false;
            m_job.groups.clear();
            const qint64 since = m_lastMusicBrainz.isValid() ? m_lastMusicBrainz.elapsed() : kMusicBrainzGapMs;
            m_wait.start(int(std::max<qint64>(0, kMusicBrainzGapMs - since)));
            return;
        }
        finish(noCover(m_job.song), !m_job.failed);
        return;
    }
    const Source source = m_job.others.takeFirst();
    const SongInfo song = searched();
    QUrl url = source == Source::ITunes ? m_iTunes : m_deezer;
    const auto encoded = [](const QString& text) { return QString::fromLatin1(QUrl::toPercentEncoding(text)); };
    url.setPath(url.path() + u"/search"_s);
    if (source == Source::ITunes) {
        url.setQuery(u"term="_s + encoded(song.artist.simplified() + u' ' + song.title.simplified()) +
                     u"&media=music&entity=song&limit=10"_s);
    } else {
        url.setQuery(u"q="_s + encoded(u"artist:"_s + quoted(song.artist.simplified()) + u" track:"_s +
                                       quoted(song.title.simplified())) +
                     u"&limit=10"_s);
    }
    m_reply = get(url);
    connect(m_reply, &QNetworkReply::finished, this, [this, reply = m_reply.data(), source] { onOther(reply, source); });
}

bool SongArtwork::trusted(const QUrl& image) const
{
    // A picture's address comes from the answer: only over https, or from the server asked
    // (the tests' own).
    if (!image.isValid()) {
        return false;
    }
    return image.scheme() == u"https" || image.host() == m_iTunes.host() || image.host() == m_deezer.host();
}

void SongArtwork::onOther(QNetworkReply* reply, Source source)
{
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
        qCDebug(lcPlayer) << "no cover search:" << reply->errorString();
        m_job.failed = true;
        askNextOther();
        return;
    }
    const QByteArray json = reply->read(kMaxImage);
    QUrl image = source == Source::ITunes ? iTunesCover(json, searched()) : deezerCover(json, searched());
    if (!trusted(image)) {
        askNextOther();
        return;
    }
    m_reply = get(image);
    connect(m_reply, &QNetworkReply::finished, this, [this, reply = m_reply.data(), source] { onOtherImage(reply, source); });
}

void SongArtwork::onOtherImage(QNetworkReply* reply, Source source)
{
    reply->deleteLater();
    const QByteArray data = reply->error() == QNetworkReply::NoError ? reply->read(kMaxImage) : QByteArray();
    const QByteArray type = recordingfile::imageType(data);
    if (type.isEmpty()) {
        m_job.failed = m_job.failed || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 404;
        askNextOther();
        return;
    }
    deliver(data, type, reply->url(), source == Source::ITunes ? u"iTunes"_s : u"Deezer"_s);
}

QString SongArtwork::savedCover(const QString& folder, const SongInfo& song)
{
    if (folder.isEmpty() || song.artist.isEmpty()) {
        return {};
    }
    const QString name = QString::fromLatin1(
        QCryptographicHash::hash(keyOf(song).toUtf8(), QCryptographicHash::Sha1).toHex());
    const QDir dir(folder);
    for (const QString& file : QStringList{name + u".jpg"_s, name + u".png"_s}) {
        if (QFileInfo::exists(dir.filePath(file))) {
            return dir.filePath(file);
        }
    }
    return {};
}

void SongArtwork::deliver(const QByteArray& data, const QByteArray& type, const QUrl& from, const QString& source)
{
    Art art{.song = m_job.song, .url = from, .image = data, .mimeType = type, .source = source};
    if (!m_folder.isEmpty() && QDir().mkpath(m_folder)) {
        const QByteArray hash =
            QCryptographicHash::hash(m_job.key.toUtf8(), QCryptographicHash::Sha1).toHex();
        const QString path = QDir(m_folder).filePath(QString::fromLatin1(hash) +
                                                     (type == "image/png" ? u".png"_s : u".jpg"_s));
        QSaveFile file(path);
        if (file.open(QIODevice::WriteOnly) && file.write(data) == data.size() && file.commit()) {
            art.url = QUrl::fromLocalFile(path);
        }
    }
    finish(art, true);
}

void SongArtwork::finish(Art art, bool remember)
{
    art.match = m_job.match;
    if (remember) {
        if (!m_known.contains(m_job.key)) {
            m_order.append(m_job.key);
        }
        m_known.insert(m_job.key, art);
        while (m_order.size() > kKept) {
            m_known.remove(m_order.takeFirst());
        }
    }
    qCDebug(lcPlayer) << "cover for" << art.song.display() << (art.isNull() ? u"none"_s : art.url.toString());
    Q_EMIT found(art);
    next();
}

} // namespace radiobox::services
