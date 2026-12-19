#include "services/player/sleep_timer.h"

#include "services/player/player.h"
#include "services/player/player_logging.h"

#include <QDateTime>

#include <algorithm>

namespace radiobox::services {

namespace {

constexpr qint64 kSecond = 1000;
constexpr qint64 kMinute = 60 * kSecond;

} // namespace

SleepTimer::SleepTimer(QObject* parent, Clock clock)
    : QObject(parent)
    , m_clock(clock ? std::move(clock) : Clock([] { return QDateTime::currentMSecsSinceEpoch(); }))
{
    m_timer.setInterval(250);
    connect(&m_timer, &QTimer::timeout, this, &SleepTimer::tick);
}

SleepTimer::~SleepTimer() = default;

int SleepTimer::remainingSeconds() const
{
    if (m_mode == Mode::Off) {
        return 0;
    }
    return int(std::max<qint64>(0, m_endsAt - m_clock() + kSecond - 1) / kSecond);
}

void SleepTimer::start(int minutes)
{
    m_endsAt = m_clock() + std::clamp(minutes, 1, 24 * 60) * kMinute;
    m_fadeMs = kFadeSeconds * kSecond;
    setFade(1.0);
    setMode(Mode::Minutes);
    qCInfo(lcTimers) << "sleep timer:" << minutes << "minutes";
    m_timer.start();
    tick();
}

void SleepTimer::startEndOfSong()
{
    m_endsAt = m_clock() + kSongLimitMinutes * kMinute;
    m_fadeMs = kFadeSeconds * kSecond;
    setFade(1.0);
    setMode(Mode::EndOfSong);
    qCInfo(lcTimers) << "sleep timer: end of the song";
    m_timer.start();
    tick();
}

void SleepTimer::cancel()
{
    m_timer.stop();
    setFade(1.0);
    setMode(Mode::Off);
}

void SleepTimer::songChanged()
{
    if (m_mode != Mode::EndOfSong) {
        return;
    }
    // The next song has begun: a short fade over its first seconds, then stop.
    m_fadeMs = kSongFadeSeconds * kSecond;
    m_endsAt = std::min(m_endsAt, m_clock() + m_fadeMs);
    tick();
}

bool SleepTimer::isFading() const
{
    return m_mode != Mode::Off && m_endsAt - m_clock() < m_fadeMs;
}

void SleepTimer::tick()
{
    if (m_mode == Mode::Off) {
        return;
    }
    const qint64 left = m_endsAt - m_clock();
    if (left <= 0) {
        m_timer.stop();
        setFade(0.0);
        setMode(Mode::Off);
        qCInfo(lcTimers) << "sleep timer: time is up";
        Q_EMIT expired();
        // The next start plays at the listener's volume again.
        setFade(1.0);
        return;
    }
    setFade(left >= m_fadeMs ? 1.0 : double(left) / double(m_fadeMs));
    const int remaining = remainingSeconds();
    if (remaining != m_lastRemaining) {
        m_lastRemaining = remaining;
        Q_EMIT remainingChanged(remaining);
    }
}

void SleepTimer::setMode(Mode mode)
{
    if (mode != m_mode) {
        m_mode = mode;
        m_lastRemaining = -1;
        Q_EMIT modeChanged(mode);
        Q_EMIT remainingChanged(remainingSeconds());
    }
}

void SleepTimer::setFade(double factor)
{
    if (factor != m_fade) {
        m_fade = factor;
        Q_EMIT fadeChanged(factor);
    }
}

void SleepTimer::attach(Player* player)
{
    m_player = player;
    connect(this, &SleepTimer::fadeChanged, player, &Player::setFade);
    connect(this, &SleepTimer::expired, player, &Player::stop);
    connect(player, &Player::songChanged, this, [this](const SongInfo& song) {
        if (!song.isEmpty()) {
            songChanged();
        }
    });
}

} // namespace radiobox::services
