#pragma once

#include "services/player/recorder.h"

#include <QObject>
#include <QString>

namespace radiobird::core {
class Settings;
}

namespace radiobird::services {

class AlarmClock;
class Player;

/// Keeps the player, its equalizer and the alarm in step with the settings file, both ways:
/// what is stored is applied at start and whenever the settings change, and what the listener
/// changes on the player (volume, mute, equalizer, alarm) is stored.
class PlayerSettings : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(PlayerSettings)

public:
    /// displayName names the default recordings folder: Music/<displayName>.
    PlayerSettings(core::Settings* settings, const QString& displayName, QObject* parent = nullptr);
    ~PlayerSettings() override;

    void bind(Player* player);
    void bind(AlarmClock* alarm);

    /// The recording settings as the Recorder takes them.
    [[nodiscard]] RecordingOptions recordingOptions() const;
    [[nodiscard]] QString defaultRecordingFolder() const;

private:
    core::Settings* m_settings;
    QString m_displayName;
};

} // namespace radiobird::services
