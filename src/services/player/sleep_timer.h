#pragma once

#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>

namespace radiobox::services {

class Player;

/// Stops playing after a time, or when the song ends, fading the sound out over the last
/// minute. It reads the wall clock at every tick rather than trusting a timer's count, so a
/// computer that slept past the end stops playing as it wakes.
class SleepTimer : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(SleepTimer)
    Q_PROPERTY(Mode mode READ mode NOTIFY modeChanged)
    Q_PROPERTY(int remainingSeconds READ remainingSeconds NOTIFY remainingChanged)

public:
    /// Milliseconds since the epoch; tests give their own.
    using Clock = std::function<qint64()>;

    enum class Mode
    {
        Off,
        Minutes,
        EndOfSong,
    };
    Q_ENUM(Mode)

    static constexpr int kFadeSeconds = 60;
    /// Fade after the title changes in end-of-song mode.
    static constexpr int kSongFadeSeconds = 8;
    /// End-of-song mode stops anyway after this, for stations that never change the title.
    static constexpr int kSongLimitMinutes = 30;

    explicit SleepTimer(QObject* parent = nullptr, Clock clock = {});
    ~SleepTimer() override;

    [[nodiscard]] Mode mode() const { return m_mode; }
    [[nodiscard]] bool isActive() const { return m_mode != Mode::Off; }
    /// Seconds to the end; in end-of-song mode, to the safety limit until the song changes.
    [[nodiscard]] int remainingSeconds() const;
    /// In the fade at its end: the sound gets quieter while the volume does not move.
    [[nodiscard]] bool isFading() const;
    /// The volume factor for the fade, 1 until the fade begins, 0 at the end.
    [[nodiscard]] double fadeFactor() const { return m_fade; }

    /// Stop after this many minutes (1 to 1440).
    void start(int minutes);
    /// Stop when the next song begins (the title changes).
    void startEndOfSong();
    void cancel();

    /// Follow a player: its sound fades, it stops at the end, and its songs end the
    /// end-of-song mode. The player's fade is restored when the timer is cancelled or ends.
    void attach(Player* player);
    /// The title changed (attach() calls it).
    void songChanged();
    /// Reads the clock now (the internal timer calls it; tests call it after moving time).
    void tick();

Q_SIGNALS:
    void modeChanged(radiobox::services::SleepTimer::Mode mode);
    void remainingChanged(int seconds);
    void fadeChanged(double factor);
    /// Time is up: stop playing.
    void expired();

private:
    void setMode(Mode mode);
    void setFade(double factor);

    Clock m_clock;
    QTimer m_timer;
    Mode m_mode = Mode::Off;
    qint64 m_endsAt = 0;
    qint64 m_fadeMs = 0;
    double m_fade = 1.0;
    int m_lastRemaining = -1;
    QPointer<Player> m_player;
};

} // namespace radiobox::services
