#pragma once

#include "services/player/alarm_clock.h"
#include "services/player/sleep_timer.h"
#include "services/player/station.h"
#include "ui/model/player_tools.h"

#include <QPointer>

namespace radiobox::core {
class Settings;
} // namespace radiobox::core

namespace radiobox::services {
class Player;
class PlayerSettings;
class Visualizer;
namespace catalogue {
class Catalogue;
} // namespace catalogue
} // namespace radiobox::services

namespace radiobox::ui::model {
class Library;
} // namespace radiobox::ui::model

namespace radiobox::app {

class PlayerAdapter;

/// The equalizer, the sleep timer, the alarm, the streams and the visualizer of the real player,
/// as the window's player screens ask for them. The equalizer, the loudness levelling and the
/// alarm are kept in the settings (services::PlayerSettings); so are the visualizer's choice and
/// the sleep timer's last time. The alarm rings only while the app runs.
class PlayerToolsAdapter : public ui::model::PlayerTools
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(PlayerToolsAdapter)

public:
    PlayerToolsAdapter(services::Player& player, PlayerAdapter& adapter, services::catalogue::Catalogue& catalogue,
                       ui::model::Library& library, core::Settings& settings, QObject* parent = nullptr);
    ~PlayerToolsAdapter() override;

    [[nodiscard]] ui::model::EqualizerState equalizer() const override;
    void setEqualizerOn(bool on) override;
    void setBand(int band, int db) override;
    void applyPreset(const QString& name) override;
    void resetEqualizer() override;
    void setSameLoudness(bool on) override;

    [[nodiscard]] int sleepSecondsLeft() const override;
    [[nodiscard]] int sleepMinutes() const override;
    void startSleep(int minutes) override;
    void stopSleep() override;

    [[nodiscard]] ui::model::AlarmState alarm() const override;
    void setAlarm(const ui::model::AlarmState& alarm) override;
    [[nodiscard]] QDateTime nextAlarm() const override;

    [[nodiscard]] ui::model::StationFacts facts() const override;
    void chooseStream(int index) override;

    [[nodiscard]] ui::model::VisualizerMode visualizerMode() const override;
    void setVisualizerMode(ui::model::VisualizerMode mode) override;
    void setVisualizerRunning(bool running) override;
    [[nodiscard]] bool isVisualizerRunning() const override { return m_running; }

    /// The words of a stream's facts: "AAC · 192 kbps · 44.1 kHz stereo".
    [[nodiscard]] static QString streamText(const services::StreamFacts& facts, bool withRate);
    /// "jazz,bebop,vocal jazz,swing" as "Jazz, bebop, vocal jazz": the first three.
    [[nodiscard]] static QString stylesText(const QString& tags, const QStringList& ownPlaces = {});

private:
    void showInBar();
    void readStation();
    void ring(const services::Alarm& alarm);
    void runVisualizer();

    services::Player& m_player;
    PlayerAdapter& m_adapter;
    services::catalogue::Catalogue& m_catalogue;
    ui::model::Library& m_library;
    core::Settings& m_settings;
    std::unique_ptr<services::PlayerSettings> m_binding;
    services::SleepTimer m_sleep;
    services::AlarmClock m_alarm;
    QString m_factsFor;
    /// The stream each choice of facts() stands for.
    mutable QList<int> m_choiceStreams;
    QString m_place;
    QString m_language;
    QString m_styles;
    bool m_running = false;
    QPointer<services::Visualizer> m_visualizer;
};

} // namespace radiobox::app
