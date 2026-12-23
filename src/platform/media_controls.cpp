#include "platform/media_controls.h"

#include "platform/platform_logging.h"

#ifdef RADIOBOX_HAVE_MPRIS
#include "platform/mpris/mpris_service.h"

#include <QDBusConnection>
#endif

#include <algorithm>
#include <cmath>
#include <utility>

namespace radiobox::platform {

MediaControls::MediaControls(Identity identity, QObject* parent)
    : QObject(parent)
    , m_identity(std::move(identity))
{}

MediaControls::~MediaControls() = default;

QString MediaControls::busName(const QProcessEnvironment& environment, const QString& appName)
{
    for (const char* sandbox : {"FLATPAK_ID", "SNAP_INSTANCE_NAME"}) {
        const QString name = environment.value(QString::fromLatin1(sandbox));
        if (!name.isEmpty()) {
            return name;
        }
    }
    return appName;
}

bool MediaControls::publish()
{
    if (m_backend != nullptr) {
        return true;
    }
#ifdef RADIOBOX_HAVE_MPRIS
    auto service = std::make_unique<MprisService>(this);
    if (!service->registerOn(QDBusConnection::sessionBus())) {
        return false;
    }
    m_backend = std::move(service);
    return true;
#else
    qCDebug(lcPlatform) << "no media controls on this system";
    return false;
#endif
}

void MediaControls::setStatus(Status status)
{
    if (status != m_status) {
        m_status = status;
        Q_EMIT changed();
    }
}

void MediaControls::setNowPlaying(const NowPlaying& now)
{
    if (now == m_now) {
        return;
    }
    // A new song (or station) is a new track; a cover arriving for the same song is not.
    if (now.title != m_now.title || now.artist != m_now.artist || now.station != m_now.station) {
        ++m_track;
    }
    m_now = now;
    Q_EMIT changed();
}

void MediaControls::setVolume(double volume)
{
    volume = std::isfinite(volume) ? std::clamp(volume, 0.0, 1.0) : 0.0;
    if (std::abs(volume - m_volume) > 1e-9) {
        m_volume = volume;
        Q_EMIT changed();
    }
}

void MediaControls::setCanGoNext(bool can)
{
    if (can != m_canGoNext) {
        m_canGoNext = can;
        Q_EMIT changed();
    }
}

void MediaControls::setCanGoPrevious(bool can)
{
    if (can != m_canGoPrevious) {
        m_canGoPrevious = can;
        Q_EMIT changed();
    }
}

} // namespace radiobox::platform
