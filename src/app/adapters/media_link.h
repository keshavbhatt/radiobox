#pragma once

#include "platform/media_controls.h"
#include "ui/model/playing_state.h"

#include <QObject>
#include <QPointer>

class QWidget;

namespace radiobird::ui::model {
class Library;
class Player;
} // namespace radiobird::ui::model

namespace radiobird::app {

/// The desktop's media controls (MPRIS on Linux) kept in step with the player the window shows,
/// and what they ask for done there: play and stop, the next and previous favourite, the
/// volume, showing the window and quitting.
class MediaLink : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(MediaLink)

public:
    MediaLink(platform::MediaControls& controls, ui::model::Player& player, ui::model::Library& library,
              QWidget& window, QObject* parent = nullptr);
    ~MediaLink() override;

    /// Sound wanted (connecting, playing, fetching again) is Playing; a radio has no pause.
    [[nodiscard]] static platform::MediaControls::Status statusOf(const ui::model::PlayingState& state);
    /// The song and station, with the song's cover, else the station's own picture file.
    [[nodiscard]] static platform::NowPlaying nowPlayingOf(const ui::model::PlayingState& state);

private:
    void sync();
    void raiseWindow();

    platform::MediaControls& m_controls;
    ui::model::Player& m_player;
    ui::model::Library& m_library;
    QPointer<QWidget> m_window;
};

} // namespace radiobird::app
