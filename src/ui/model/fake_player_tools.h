#pragma once

#include "ui/model/player_tools.h"

#include <QTimer>

namespace radiobox::ui::model {

class FakePlayer;

/// The equalizer, timers, streams and visualizer over the fake player, as the mocks draw them:
/// the Jazz preset, Jazz Cellar's three streams, bars shaped like the mock's. The sleep timer and
/// the equalizer's switch show in the fake player's state, as the real ones do in the bar.
class FakePlayerTools : public PlayerTools
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(FakePlayerTools)

public:
    explicit FakePlayerTools(FakePlayer& player, QObject* parent = nullptr);
    ~FakePlayerTools() override;

    [[nodiscard]] EqualizerState equalizer() const override { return m_eq; }
    void setEqualizerOn(bool on) override;
    void setBand(int band, int db) override;
    void applyPreset(const QString& name) override;
    void resetEqualizer() override;
    void setSameLoudness(bool on) override;

    [[nodiscard]] int sleepSecondsLeft() const override { return m_sleepLeft; }
    [[nodiscard]] int sleepMinutes() const override { return m_sleepMinutes; }
    void startSleep(int minutes) override;
    void stopSleep() override;
    /// Sets the time left as it is, for pictures ("24:10").
    void setSleepSecondsLeft(int seconds);

    [[nodiscard]] AlarmState alarm() const override { return m_alarm; }
    void setAlarm(const AlarmState& alarm) override;
    [[nodiscard]] QDateTime nextAlarm() const override;

    [[nodiscard]] StationFacts facts() const override;
    void chooseStream(int index) override;

    [[nodiscard]] VisualizerMode visualizerMode() const override { return m_mode; }
    void setVisualizerMode(VisualizerMode mode) override;
    void setVisualizerRunning(bool running) override;
    [[nodiscard]] bool isVisualizerRunning() const override { return m_running; }
    [[nodiscard]] FakePlayer& player() const { return m_player; }
    /// Frames sent since the start, to tell that none come while nothing shows them.
    [[nodiscard]] int framesSent() const { return m_frames; }
    /// One frame shaped like the mock's bars; `seed` 0 is the mock's own.
    [[nodiscard]] static QList<float> mockLevels(int count, quint32 seed = 0);
    /// A wave as the player reads it, 0 to 1 about the middle, for the ring's loop.
    [[nodiscard]] static QList<float> waveLevels(int count, quint32 seed = 0);
    /// The spectrum's, for Mirror and Glow: notes and their overtones as narrow peaks, falling
    /// from the low notes to the high ones.
    [[nodiscard]] static QList<float> mirrorLevels(int count, quint32 seed = 0);
    /// Each column's colour to go with mirrorLevels().
    [[nodiscard]] static QList<QRgb> mirrorColours(int count, quint32 seed = 0);

private:
    void showInBar();
    void frame();

    FakePlayer& m_player;
    EqualizerState m_eq;
    int m_sleepLeft = -1;
    int m_sleepMinutes = 30;
    QTimer m_sleepTick;
    AlarmState m_alarm;
    int m_stream = 0;
    VisualizerMode m_mode = VisualizerMode::Bars;
    bool m_running = false;
    QTimer m_frameTick;
    int m_frames = 0;
};

} // namespace radiobox::ui::model
