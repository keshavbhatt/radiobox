#pragma once

#include <memory>

namespace radiobird::core {
class Settings;
}

namespace radiobird::platform {
class WakeWatcher;
}
namespace radiobird::services {
class Player;
class Recorder;
class SongArtwork;
class RecordingsIndex;
namespace catalogue {
class Catalogue;
}
namespace library {
class Library;
}
} // namespace radiobird::services

namespace radiobird::app {

class CatalogueAdapter;
class LibraryAdapter;
class LogoFetcher;
class OptionsAdapter;
class PlayerAdapter;
class PlayerToolsAdapter;
class RecordingsAdapter;

/// The services the window shows: the station list, the user's library and the player, started
/// in the user's folders, each behind the interface's adapter.
class RealData
{
public:
    explicit RealData(core::Settings& settings);
    ~RealData();
    RealData(const RealData&) = delete;
    RealData& operator=(const RealData&) = delete;
    RealData(RealData&&) = delete;
    RealData& operator=(RealData&&) = delete;

    [[nodiscard]] CatalogueAdapter* catalogue() const { return m_catalogueAdapter.get(); }
    [[nodiscard]] LibraryAdapter* library() const { return m_libraryAdapter.get(); }
    [[nodiscard]] PlayerAdapter* player() const { return m_playerAdapter.get(); }
    [[nodiscard]] RecordingsAdapter* recordings() const { return m_recordingsAdapter.get(); }
    [[nodiscard]] PlayerToolsAdapter* tools() const { return m_toolsAdapter.get(); }
    [[nodiscard]] OptionsAdapter* options() const { return m_optionsAdapter.get(); }

private:
    std::unique_ptr<services::catalogue::Catalogue> m_catalogue;
    std::unique_ptr<services::library::Library> m_library;
    std::unique_ptr<services::Player> m_player;
    std::unique_ptr<services::Recorder> m_recorder;
    std::unique_ptr<services::RecordingsIndex> m_recordings;
    std::unique_ptr<services::SongArtwork> m_artwork;
    std::unique_ptr<platform::WakeWatcher> m_wake;
    std::unique_ptr<CatalogueAdapter> m_catalogueAdapter;
    std::unique_ptr<LibraryAdapter> m_libraryAdapter;
    std::unique_ptr<PlayerAdapter> m_playerAdapter;
    std::unique_ptr<RecordingsAdapter> m_recordingsAdapter;
    std::unique_ptr<PlayerToolsAdapter> m_toolsAdapter;
    std::unique_ptr<OptionsAdapter> m_optionsAdapter;
    std::unique_ptr<LogoFetcher> m_logos;
};

} // namespace radiobird::app
