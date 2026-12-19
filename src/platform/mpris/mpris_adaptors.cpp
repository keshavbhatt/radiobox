#include "platform/mpris/mpris_adaptors.h"

#include "platform/platform_logging.h"

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace radiobird::platform {

QString mpris::statusName(MediaControls::Status status)
{
    switch (status) {
    case MediaControls::Status::Playing:
        return u"Playing"_s;
    case MediaControls::Status::Paused:
        return u"Paused"_s;
    case MediaControls::Status::Stopped:
        break;
    }
    return u"Stopped"_s;
}

QDBusObjectPath mpris::trackPath(const MediaControls& controls)
{
    // An object path allows letters, digits and _ between its slashes.
    QString path;
    for (const QString& part : controls.identity().desktopEntry.split(u'.', Qt::SkipEmptyParts)) {
        QString clean;
        for (const QChar ch : part) {
            clean.append(ch.isLetterOrNumber() && ch.unicode() < 128 ? ch : u'_');
        }
        path += u'/' + clean;
    }
    if (path.isEmpty()) {
        path = u"/app"_s;
    }
    return QDBusObjectPath(path + u"/track/"_s + QString::number(controls.track()));
}

QVariantMap mpris::metadata(const MediaControls& controls)
{
    const NowPlaying& now = controls.nowPlaying();
    QVariantMap map;
    map.insert(u"mpris:trackid"_s, QVariant::fromValue(trackPath(controls)));
    const QString title = now.title.isEmpty() ? now.station : now.title;
    if (!title.isEmpty()) {
        map.insert(u"xesam:title"_s, title);
    }
    if (!now.artist.isEmpty()) {
        map.insert(u"xesam:artist"_s, QStringList{now.artist});
    }
    if (!now.station.isEmpty()) {
        map.insert(u"xesam:album"_s, now.station);
    }
    if (now.artUrl.isValid() && !now.artUrl.isEmpty()) {
        map.insert(u"mpris:artUrl"_s, now.artUrl.toString(QUrl::FullyEncoded));
    }
    return map;
}

QVariantMap mpris::playerState(const MediaControls& controls)
{
    return QVariantMap{
        {u"PlaybackStatus"_s, statusName(controls.status())},
        {u"Metadata"_s, metadata(controls)},
        {u"Volume"_s, controls.volume()},
        {u"CanGoNext"_s, controls.canGoNext()},
        {u"CanGoPrevious"_s, controls.canGoPrevious()},
        {u"CanPlay"_s, controls.canPlay()},
        {u"CanPause"_s, controls.status() == MediaControls::Status::Playing},
    };
}

QVariantMap mpris::changes(const QVariantMap& before, const QVariantMap& after)
{
    QVariantMap out;
    for (auto it = after.cbegin(); it != after.cend(); ++it) {
        if (!before.contains(it.key()) || before.value(it.key()) != it.value()) {
            out.insert(it.key(), it.value());
        }
    }
    return out;
}

MprisRootAdaptor::MprisRootAdaptor(MediaControls* controls, QObject* object)
    : QDBusAbstractAdaptor(object)
    , m_controls(controls)
{}

QString MprisRootAdaptor::identity() const
{
    return m_controls->identity().displayName;
}

QString MprisRootAdaptor::desktopEntry() const
{
    return m_controls->identity().desktopEntry;
}

void MprisRootAdaptor::Raise()
{
    Q_EMIT m_controls->raiseRequested();
}

void MprisRootAdaptor::Quit()
{
    Q_EMIT m_controls->quitRequested();
}

MprisPlayerAdaptor::MprisPlayerAdaptor(MediaControls* controls, QObject* object)
    : QDBusAbstractAdaptor(object)
    , m_controls(controls)
{}

QString MprisPlayerAdaptor::playbackStatus() const
{
    return mpris::statusName(m_controls->status());
}

void MprisPlayerAdaptor::setRate(double rate)
{
    // A live stream plays at its own pace; the spec lets a player keep 1.0.
    qCDebug(lcPlatform) << "rate" << rate << "ignored";
}

QVariantMap MprisPlayerAdaptor::metadata() const
{
    return mpris::metadata(*m_controls);
}

double MprisPlayerAdaptor::volume() const
{
    return m_controls->volume();
}

void MprisPlayerAdaptor::setVolume(double volume)
{
    if (std::isfinite(volume)) {
        Q_EMIT m_controls->volumeRequested(std::clamp(volume, 0.0, 1.0));
    }
}

bool MprisPlayerAdaptor::canGoNext() const
{
    return m_controls->canGoNext();
}

bool MprisPlayerAdaptor::canGoPrevious() const
{
    return m_controls->canGoPrevious();
}

bool MprisPlayerAdaptor::canPlay() const
{
    return m_controls->canPlay();
}

bool MprisPlayerAdaptor::canPause() const
{
    return m_controls->status() == MediaControls::Status::Playing;
}

void MprisPlayerAdaptor::Next()
{
    if (m_controls->canGoNext()) {
        Q_EMIT m_controls->nextRequested();
    }
}

void MprisPlayerAdaptor::Previous()
{
    if (m_controls->canGoPrevious()) {
        Q_EMIT m_controls->previousRequested();
    }
}

void MprisPlayerAdaptor::Pause()
{
    if (canPause()) {
        Q_EMIT m_controls->pauseRequested();
    }
}

void MprisPlayerAdaptor::PlayPause()
{
    if (canPause() || canPlay()) {
        Q_EMIT m_controls->playPauseRequested();
    }
}

void MprisPlayerAdaptor::Stop()
{
    Q_EMIT m_controls->stopRequested();
}

void MprisPlayerAdaptor::Play()
{
    if (canPlay()) {
        Q_EMIT m_controls->playRequested();
    }
}

void MprisPlayerAdaptor::Seek(qlonglong offset)
{
    Q_UNUSED(offset)
}

void MprisPlayerAdaptor::SetPosition(const QDBusObjectPath& track, qlonglong position)
{
    Q_UNUSED(track)
    Q_UNUSED(position)
}

void MprisPlayerAdaptor::OpenUri(const QString& uri)
{
    // SupportedUriSchemes is empty: nothing may be opened from outside.
    qCDebug(lcPlatform) << "OpenUri refused:" << uri;
}

} // namespace radiobird::platform
