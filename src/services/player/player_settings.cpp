#include "services/player/player_settings.h"

#include "core/settings/settings.h"
#include "services/player/alarm_clock.h"
#include "services/player/equalizer.h"
#include "services/player/player.h"

#include <QDir>
#include <QStandardPaths>

#include <optional>

namespace radiobird::services {

namespace {

/// Seconds kept before and after each song when "Keep a few seconds" is on.
constexpr int kMarginSeconds = 3;

Player::Buffer toPlayer(core::Settings::Buffer buffer)
{
    switch (buffer) {
    case core::Settings::Buffer::Short:
        return Player::Buffer::Short;
    case core::Settings::Buffer::Long:
        return Player::Buffer::Long;
    case core::Settings::Buffer::Normal:
        break;
    }
    return Player::Buffer::Normal;
}

} // namespace

PlayerSettings::PlayerSettings(core::Settings* settings, const QString& displayName, QObject* parent)
    : QObject(parent)
    , m_settings(settings)
    , m_displayName(displayName)
{}

PlayerSettings::~PlayerSettings() = default;

void PlayerSettings::bind(Player* player)
{
    core::Settings* settings = m_settings;
    player->setBuffer(toPlayer(settings->buffer()));
    player->setFadeBetweenStations(settings->fadeBetweenStations());
    player->setPreferLightStream(settings->preferLightStream());
    player->setVolume(settings->volume());
    player->setMuted(settings->muted());
    player->setLoudnessLevelling(settings->loudnessLevelling());
    player->setAudioDevice(settings->audioDevice());
    const QByteArray equalizer = settings->equalizer();
    if (!equalizer.isEmpty()) {
        player->equalizer()->fromJson(equalizer);
    }

    // Settings to the player.
    connect(settings, &core::Settings::volumeChanged, player, &Player::setVolume);
    connect(settings, &core::Settings::mutedChanged, player, &Player::setMuted);
    connect(settings, &core::Settings::loudnessLevellingChanged, player, &Player::setLoudnessLevelling);
    connect(settings, &core::Settings::audioDeviceChanged, player, &Player::setAudioDevice);
    connect(settings, &core::Settings::bufferChanged, player,
            [player](core::Settings::Buffer buffer) { player->setBuffer(toPlayer(buffer)); });
    connect(settings, &core::Settings::fadeBetweenStationsChanged, player, &Player::setFadeBetweenStations);
    connect(settings, &core::Settings::preferLightStreamChanged, player, &Player::setPreferLightStream);

    // The player to the settings.
    connect(player, &Player::volumeChanged, settings, &core::Settings::setVolume);
    connect(player, &Player::mutedChanged, settings, &core::Settings::setMuted);
    connect(player, &Player::loudnessLevellingChanged, settings, &core::Settings::setLoudnessLevelling);
    connect(player, &Player::audioDeviceChanged, settings, &core::Settings::setAudioDevice);
    Equalizer* const eq = player->equalizer();
    connect(eq, &Equalizer::changed, settings, [settings, eq] { settings->setEqualizer(eq->toJson()); });
}

void PlayerSettings::bind(AlarmClock* alarm)
{
    if (const std::optional<Alarm> stored = Alarm::fromJson(m_settings->alarm())) {
        alarm->setAlarm(*stored);
    }
    core::Settings* settings = m_settings;
    connect(alarm, &AlarmClock::alarmChanged, settings,
            [settings](const Alarm& changed) { settings->setAlarm(changed.toJson()); });
}

QString PlayerSettings::defaultRecordingFolder() const
{
    QString music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if (music.isEmpty()) {
        music = QDir::homePath();
    }
    return QDir(music).filePath(m_displayName);
}

RecordingOptions PlayerSettings::recordingOptions() const
{
    RecordingOptions options;
    options.folder = m_settings->recordingFolder();
    if (options.folder.isEmpty()) {
        options.folder = defaultRecordingFolder();
    }
    options.perSong = m_settings->recordingPerSong();
    options.songPattern = m_settings->recordingNamePattern();
    options.marginSeconds = m_settings->recordingKeepMargin() ? kMarginSeconds : 0;
    options.skipIncompleteFirst = m_settings->recordingSkipIncomplete();
    return options;
}

} // namespace radiobird::services
