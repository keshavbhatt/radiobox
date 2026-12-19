#include "app/adapters/logo_fetcher.h"

#include "services/plain_request.h"
#include "ui/parts/station_art.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QThreadPool>
#include <QUrl>

#include <algorithm>
#include <utility>

using namespace Qt::StringLiterals;

namespace radiobird::app {

namespace {

Q_LOGGING_CATEGORY(lcLogos, "radiobird.logos", QtWarningMsg)

/// A logo smaller than this on its longer side is a browser tab's icon: the tile looks better.
constexpr int kSmallest = 48;
/// The most pixels a picture may have before it is read: a logo needs far fewer.
constexpr int kMostMegapixels = 4;
constexpr int kAllocationMb = 64;

/// The largest picture in the bytes (an icon file holds several), or none.
QImage largestPicture(const QByteArray& bytes)
{
    const QByteArray format = logoFormat(bytes);
    if (format.isEmpty()) {
        return {};
    }
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, format);
    reader.setAutoDetectImageFormat(false);
    reader.setAllocationLimit(kAllocationMb);
    reader.setAutoTransform(true);
    QImage best;
    const int count = std::max(1, reader.imageCount());
    for (int i = 0; i < count; ++i) {
        if (i > 0 && !reader.jumpToImage(i)) {
            break;
        }
        const QSize size = reader.size();
        if (size.isValid() && qint64{size.width()} * size.height() > qint64{kMostMegapixels} * 1'000'000) {
            continue;
        }
        QImage image = reader.read();
        if (!image.isNull() && image.width() * image.height() > best.width() * best.height()) {
            best = std::move(image);
        }
    }
    return best;
}

/// Deletes the oldest logos until the folder holds no more than its bound.
void trim(const QString& folder)
{
    QDir dir(folder);
    QFileInfoList files = dir.entryInfoList({u"*.png"_s, u"*.none"_s}, QDir::Files, QDir::Time | QDir::Reversed);
    qint64 total = 0;
    for (const QFileInfo& file : std::as_const(files)) {
        total += file.size();
    }
    for (const QFileInfo& file : std::as_const(files)) {
        if (total <= LogoFetcher::kFolderBytes) {
            break;
        }
        total -= file.size();
        QFile::remove(file.absoluteFilePath());
    }
}

} // namespace

/// The picture format the bytes start with, of those a logo comes in; empty for anything else.
/// The reader is told it, so it neither loads every image plugin to guess (PDF, TIFF and JPEG
/// 2000 among them) nor hands a file from the network to one of those.
QByteArray logoFormat(const QByteArray& bytes)
{
    const auto starts = [&bytes](QByteArrayView magic, qsizetype at = 0) { return bytes.mid(at).startsWith(magic); };
    if (starts("\x89PNG")) {
        return "png";
    }
    if (starts("\xFF\xD8\xFF")) {
        return "jpeg";
    }
    if (starts("GIF8")) {
        return "gif";
    }
    if (starts("RIFF") && starts("WEBP", 8)) {
        return "webp";
    }
    if (starts(QByteArrayView("\0\0\1\0", 4))) {
        return "ico";
    }
    if (starts("BM")) {
        return "bmp";
    }
    const QByteArray head = bytes.left(512).trimmed().toLower();
    if (head.startsWith("<svg") || (head.startsWith("<?xml") && head.contains("<svg"))) {
        return "svg";
    }
    return {};
}

LogoFetcher::LogoFetcher(QString folder, QObject* parent)
    : Logos(parent)
    , m_folder(std::move(folder))
    , m_network(new QNetworkAccessManager(this))
{
    QThreadPool::globalInstance()->start([folder = m_folder] {
        QDir().mkpath(folder);
        trim(folder);
    });
}

LogoFetcher::~LogoFetcher()
{
    for (const QPointer<QNetworkReply>& reply : std::as_const(m_replies)) {
        if (QNetworkReply* open = reply.data()) {
            open->disconnect(this);
            open->abort();
        }
    }
}

QString LogoFetcher::fileOf(const QString& address) const
{
    const QByteArray hash = QCryptographicHash::hash(address.toUtf8(), QCryptographicHash::Sha1).toHex();
    return m_folder + u'/' + QString::fromLatin1(hash) + u".png"_s;
}

void LogoFetcher::fetch(const QString& address)
{
    m_cancelled.remove(address);
    const QUrl url(address, QUrl::StrictMode);
    if (!url.isValid() || (url.scheme() != u"https"_s && url.scheme() != u"http"_s) || url.host().isEmpty() ||
        m_unreachable.contains(address)) {
        QMetaObject::invokeMethod(this, [this, address] { Q_EMIT failed(address); }, Qt::QueuedConnection);
        return;
    }
    // The folder first, on another thread: a kept logo, or one known not to be had.
    const QString file = fileOf(address);
    QPointer<LogoFetcher> self(this);
    QThreadPool::globalInstance()->start([self, address, file] {
        enum class Kept : std::uint8_t
        {
            Logo,
            None,
            Nothing,
        };
        Kept kept = Kept::Nothing;
        if (QFileInfo::exists(file)) {
            kept = Kept::Logo;
        } else if (const QFileInfo none(QString(file).replace(u".png"_s, u".none"_s)); none.exists()) {
            if (none.lastModified().daysTo(QDateTime::currentDateTime()) < kNoneDays) {
                kept = Kept::None;
            } else {
                QFile::remove(none.absoluteFilePath());
            }
        }
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, address, file, kept] {
                if (self == nullptr) {
                    return;
                }
                switch (kept) {
                case Kept::Logo:
                    Q_EMIT self->fetched(address, file);
                    break;
                case Kept::None:
                    Q_EMIT self->failed(address);
                    break;
                case Kept::Nothing:
                    if (!self->m_cancelled.remove(address)) {
                        self->download(address);
                    }
                    break;
                }
            },
            Qt::QueuedConnection);
    });
}

void LogoFetcher::download(const QString& address)
{
    if (m_replies.contains(address)) {
        return;
    }
    QNetworkRequest request = services::plainRequest(QUrl(address));
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      u"%1/%2"_s.arg(QCoreApplication::applicationName().section(u'-', 0, 0),
                                    QCoreApplication::applicationVersion()));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(kTimeoutMs);
    qCDebug(lcLogos) << "fetching" << address;
    QNetworkReply* reply = m_network->get(request);
    m_replies.insert(address, reply);
    connect(reply, &QNetworkReply::downloadProgress, this, [reply](qint64 received, qint64 total) {
        if (received > kMostBytes || total > kMostBytes) {
            reply->setProperty("tooBig", true);
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, address, reply] { finished(address, reply); });
}

void LogoFetcher::cancel(const QString& address)
{
    if (!m_replies.contains(address)) {
        m_cancelled.insert(address);
        return;
    }
    qCDebug(lcLogos) << "no longer wanted" << address;
    if (QNetworkReply* reply = m_replies.take(address).data()) {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
}

void LogoFetcher::finished(const QString& address, QNetworkReply* reply)
{
    reply->deleteLater();
    m_replies.remove(address);
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const bool tooBig = reply->property("tooBig").toBool();
    const QNetworkReply::NetworkError error = reply->error();
    // An answer that says there is no logo is remembered; a network that did not answer is not.
    const bool answered = status >= 400 || tooBig;
    qCDebug(lcLogos) << address << "answered" << status << error << (tooBig ? "too big" : "");
    if (error != QNetworkReply::NoError && !answered) {
        m_unreachable.insert(address);
        Q_EMIT failed(address);
        return;
    }
    const QByteArray bytes = tooBig || status >= 400 ? QByteArray() : reply->readAll();
    const QString file = fileOf(address);
    QPointer<LogoFetcher> self(this);
    QThreadPool::globalInstance()->start([self, address, file, bytes] {
        QImage picture = bytes.isEmpty() ? QImage() : largestPicture(bytes);
        bool kept = false;
        bool usable = false;
        if (!picture.isNull() && std::max(picture.width(), picture.height()) >= kSmallest) {
            usable = true;
            if (std::max(picture.width(), picture.height()) > kSide) {
                picture = picture.scaled(kSide, kSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            }
            // How it meets its tile, worked out once and kept in the file.
            picture.setText(ui::kLogoEdgeKey.toString(), ui::logoEdgeOf(picture).toText());
            // Whole or not at all: a full disk or a quit half way leaves no broken picture.
            QSaveFile out(file);
            kept = out.open(QIODevice::WriteOnly) && picture.save(&out, "PNG") && out.commit();
        }
        // "No logo" is remembered for a picture that is not one, not for a disk that is full.
        if (!usable) {
            QFile none(QString(file).replace(u".png"_s, u".none"_s));
            if (none.open(QIODevice::WriteOnly)) {
                none.close();
            }
        }
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, address, file, kept] {
                if (self == nullptr) {
                    return;
                }
                if (kept) {
                    Q_EMIT self->fetched(address, file);
                } else {
                    Q_EMIT self->failed(address);
                }
            },
            Qt::QueuedConnection);
    });
}

} // namespace radiobird::app
