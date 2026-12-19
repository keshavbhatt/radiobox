#include "app/adapters/media_link.h"

#include "ui/model/sources.h"

#include <QCoreApplication>
#include <QUrl>
#include <QWidget>

#include <algorithm>
#include <utility>
#include <cmath>

namespace radiobird::app {

namespace {

constexpr int kFullVolume = 100;

} // namespace

MediaLink::MediaLink(platform::MediaControls& controls, ui::model::Player& player, ui::model::Library& library,
                     QWidget& window, Hooks hooks, QObject* parent)
    : QObject(parent)
    , m_controls(controls)
    , m_player(player)
    , m_library(library)
    , m_window(&window)
    , m_hooks(std::move(hooks))
{
    connect(&m_player, &ui::model::Player::stateChanged, this, &MediaLink::sync);
    connect(&m_library, &ui::model::Library::favouritesChanged, this, &MediaLink::sync);

    connect(&m_controls, &platform::MediaControls::raiseRequested, this, &MediaLink::raiseWindow);
    connect(&m_controls, &platform::MediaControls::quitRequested, this, [this] {
        if (m_hooks.quit) {
            m_hooks.quit();
            return;
        }
        // Not quit(): that asks the window to close first, and one that closes to the tray stays.
        QCoreApplication::exit(0);
    });
    const auto start = [this] {
        const ui::model::PlayingState state = m_player.state();
        if (state.hasStation() && !state.isActive()) {
            m_player.play(state.station);
        }
    };
    const auto stop = [this] {
        if (m_player.state().isActive()) {
            m_player.stop();
        }
    };
    connect(&m_controls, &platform::MediaControls::playRequested, this, start);
    connect(&m_controls, &platform::MediaControls::pauseRequested, this, stop);
    connect(&m_controls, &platform::MediaControls::stopRequested, this, stop);
    connect(&m_controls, &platform::MediaControls::playPauseRequested, this, [this] {
        if (m_player.state().hasStation()) {
            m_player.playOrStop();
        }
    });
    connect(&m_controls, &platform::MediaControls::nextRequested, this, [this] { m_player.playNextFavourite(); });
    connect(&m_controls, &platform::MediaControls::previousRequested, this,
            [this] { m_player.playPreviousFavourite(); });
    connect(&m_controls, &platform::MediaControls::volumeRequested, this, [this](double volume) {
        m_player.setVolume(static_cast<int>(std::lround(std::clamp(volume, 0.0, 1.0) * kFullVolume)));
    });
    sync();
}

MediaLink::~MediaLink() = default;

platform::MediaControls::Status MediaLink::statusOf(const ui::model::PlayingState& state)
{
    return state.isActive() ? platform::MediaControls::Status::Playing : platform::MediaControls::Status::Stopped;
}

platform::NowPlaying MediaLink::nowPlayingOf(const ui::model::PlayingState& state)
{
    platform::NowPlaying now;
    if (!state.hasStation()) {
        return now;
    }
    now.station = state.station.name;
    now.title = state.song.title;
    now.artist = state.song.artist;
    const QString art = !state.song.coverFile.isEmpty() ? state.song.coverFile : state.station.logoFile;
    if (!art.isEmpty()) {
        now.artUrl = QUrl::fromLocalFile(art);
    }
    return now;
}

void MediaLink::sync()
{
    const ui::model::PlayingState state = m_player.state();
    m_controls.setNowPlaying(nowPlayingOf(state));
    m_controls.setStatus(statusOf(state));
    m_controls.setVolume(state.muted ? 0.0 : static_cast<double>(state.volume) / kFullVolume);
    const bool more = m_library.favouriteCount({}) > 0;
    m_controls.setCanGoNext(more);
    m_controls.setCanGoPrevious(more);
}

void MediaLink::raiseWindow()
{
    if (m_hooks.raise) {
        m_hooks.raise();
        return;
    }
    if (m_window == nullptr) {
        return;
    }
    if (m_window->isMinimized()) {
        m_window->showNormal();
    }
    m_window->show();
    m_window->raise();
    m_window->activateWindow();
}

} // namespace radiobird::app
