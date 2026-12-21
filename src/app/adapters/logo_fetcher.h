#pragma once

#include "ui/model/sources.h"

#include <QHash>
#include <QPointer>
#include <QSet>

class QNetworkAccessManager;
class QNetworkReply;

namespace radiobox::app {

/// Fetches stations' logos from the addresses the station list gives and keeps them in a folder
/// of the cache, each made small and saved as PNG. The folder has a bound: the oldest go first.
/// A logo that cannot be had (a page that says so, a file that is no picture or too big) is
/// remembered for a week, so it is not asked for at every start; one the network did not bring
/// is asked again next time. Reading and writing the folder, and making pictures of the bytes,
/// happen away from the window's thread.
/// The picture format `bytes` start with, of those a station's logo comes in (PNG, JPEG, GIF,
/// WebP, ICO, BMP, SVG); empty for anything else.
[[nodiscard]] QByteArray logoFormat(const QByteArray& bytes);

class LogoFetcher : public ui::model::Logos
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(LogoFetcher)

public:
    /// `folder`: where the logos are kept; made when needed.
    explicit LogoFetcher(QString folder, QObject* parent = nullptr);
    ~LogoFetcher() override;

    void fetch(const QString& address) override;
    void cancel(const QString& address) override;

    /// The file a logo is kept in, whether it is there or not.
    [[nodiscard]] QString fileOf(const QString& address) const;

    /// The most a logo may weigh as sent, the time it may take, and the side it is kept at.
    static constexpr qint64 kMostBytes = 512 * 1024;
    static constexpr int kTimeoutMs = 10'000;
    /// 512: enough for Now playing's picture on a screen at twice the size (it was 192 until
    /// 2026-12-21, which left good logos too small to fill it).
    static constexpr int kSide = 512;
    /// What the folder may hold before the oldest logos go.
    static constexpr qint64 kFolderBytes = 96LL * 1024 * 1024;
    /// How long a logo that cannot be had is not asked for again.
    static constexpr int kNoneDays = 7;

private:
    void download(const QString& address);
    void finished(const QString& address, QNetworkReply* reply);

    QString m_folder;
    QNetworkAccessManager* m_network;
    QHash<QString, QPointer<QNetworkReply>> m_replies;
    /// Addresses the network did not answer for, in this run.
    QSet<QString> m_unreachable;
    /// Fetches stopped while the folder was still being looked in.
    QSet<QString> m_cancelled;
};

} // namespace radiobox::app
