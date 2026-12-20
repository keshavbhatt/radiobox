#pragma once

#include "services/player/player.h"
#include "services/player/station.h"
#include "ui/model/sources.h"

#include <QPointer>

namespace radiobox::core {
class Settings;
}

namespace radiobox::services {
class Recorder;
class SongArtwork;
namespace catalogue {
class Catalogue;
}
} // namespace radiobox::services

namespace radiobox::app {

class LibraryAdapter;

/// Where recordings go: the folder chosen in Settings, else Music/Radiobox.
[[nodiscard]] QString recordingFolder(const core::Settings& settings);

/// The player as the playing bar sees it, over the player service. A station of the directory
/// plays its saved address at once while the play is counted in the directory, whose answer is
/// a fallback address; what plays goes into the history, and whether it answered goes back to
/// the station list.
class PlayerAdapter : public ui::model::Player
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(PlayerAdapter)

public:
    PlayerAdapter(services::Player& player, services::Recorder& recorder, services::catalogue::Catalogue& catalogue,
                  LibraryAdapter& library, core::Settings& settings, QObject* parent = nullptr);
    ~PlayerAdapter() override;

    [[nodiscard]] ui::model::PlayingState state() const override { return m_state; }
    void play(const ui::model::Station& station) override;
    /// play() from silence, louder over `rampMs` from the first sound (the alarm).
    void playRampingUp(const ui::model::Station& station, int rampMs);
    void stop() override;
    void playOrStop() override;
    void retry() override;
    void playPreviousFavourite() override;
    void playNextFavourite() override;
    void setVolume(int volume) override;
    void setMuted(bool muted) override;
    void setRecording(bool recording) override;

    /// The station played last, ready to play again, as the bar shows it at the start; with
    /// `play` ("Play the last station" in Settings), it plays.
    void restoreLast(bool play = false);

    /// What to do when the computer wakes or the network comes back.
    enum class WakeStep
    {
        Nothing,
        /// Fetch the stream that was playing again now.
        Reconnect,
        /// The station gave up while the network was away: try it again.
        Retry,
    };
    [[nodiscard]] static WakeStep wakeStep(services::Player::State state, bool networkReturned);
    void wake(bool networkReturned);

    /// Where song covers come from; they are asked for only while "Get covers for songs" is on.
    void setArtwork(services::SongArtwork* artwork);
    /// What the bar shows of the sleep timer (-1 off) and the equalizer, from the player's tools.
    void showTools(int sleepSecondsLeft, bool equalizerOn, bool sleepFading = false);
    /// The sleep timer stopped the station; the bar says so until something plays.
    void noteStoppedBySleep();
    /// The station the player plays, as the player takes it, from the address `first`.
    [[nodiscard]] services::Station playable(const ui::model::Station& station, const QUrl& first) const;

private:
    /// Why nothing can play, for the listener: the player library missing, too old, or not starting.
    [[nodiscard]] QString playerProblem() const;
    void start(const QUrl& address);
    void onPlayerState();
    void onSong(const services::SongInfo& song);
    void stopRecordingOfAnother(const services::Station& playing);
    void onRecorder();
    void beginHistory();
    void endHistory();
    void step(int by);
    void publish();

    services::Player& m_player;
    services::Recorder& m_recorder;
    services::catalogue::Catalogue& m_catalogue;
    LibraryAdapter& m_library;
    core::Settings& m_settings;
    ui::model::PlayingState m_state;
    /// The station whose play the directory is counting.
    QString m_resolving;
    /// The slow start of the play under way, 0 for none.
    int m_rampMs = 0;
    qint64 m_historyEntry = 0;
    qint64 m_historyStation = 0;
    services::SongInfo m_song;
    QPointer<services::SongArtwork> m_artwork;
    /// The recording the listener started: how many files it saved, and whether it leaves out a
    /// song joined in the middle (then a recording that saved nothing says why).
    bool m_recordingAsked = false;
    /// Record pressed while the last recording is still being saved: it starts once saved.
    bool m_recordAfterSaving = false;
    bool m_recordingSkipsPart = false;
    int m_recordingSaved = 0;
    /// The station the player played when the recording began; another one stops it.
    QString m_recordingStation;
    /// Its name, for what is said once it stops.
    QString m_recordingName;
    /// The length of the one whole file it made, if it made one.
    int m_recordingWholeSeconds = 0;
};

} // namespace radiobox::app
