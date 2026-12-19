#pragma once

#include "ui/model/sources.h"

#include <QPointer>

namespace radiobird::core {
class Settings;
}

namespace radiobird::services {
class Player;
class Recorder;
struct SongInfo;
struct Station;
namespace catalogue {
class Catalogue;
}
} // namespace radiobird::services

namespace radiobird::app {

class LibraryAdapter;

/// The player as the playing bar sees it, over the player service. Before a station of the
/// directory plays, its current address is asked for; what plays goes into the history, and
/// whether it answered goes back to the station list.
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
    void stop() override;
    void playOrStop() override;
    void retry() override;
    void playPreviousFavourite() override;
    void playNextFavourite() override;
    void setVolume(int volume) override;
    void setMuted(bool muted) override;
    void setRecording(bool recording) override;

    /// The station played last, ready to play again, as the bar shows it at the start.
    void restoreLast();
    /// The station the player plays, as the player takes it, from the address `first`.
    [[nodiscard]] services::Station playable(const ui::model::Station& station, const QUrl& first) const;

private:
    void start(const QUrl& address);
    void onPlayerState();
    void onSong(const services::SongInfo& song);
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
    /// The station waiting for its address.
    QString m_resolving;
    qint64 m_historyEntry = 0;
    qint64 m_historyStation = 0;
};

} // namespace radiobird::app
