#include "app/adapters/real_data.h"

#include "app/adapters/catalogue_adapter.h"
#include "app/adapters/library_adapter.h"
#include "app/adapters/logo_fetcher.h"
#include "app/adapters/options_adapter.h"
#include "app/adapters/player_adapter.h"
#include "app/adapters/player_tools_adapter.h"
#include "app/adapters/recordings_adapter.h"
#include "core/app_paths.h"
#include "core/db/connection.h"
#include "core/settings/settings.h"
#include "services/catalogue/catalogue.h"
#include "services/library/history.h"
#include "services/library/library.h"
#include "services/player/player.h"
#include "services/player/recorder.h"
#include "services/player/recordings_index.h"

#include "platform/wake_watcher.h"
#include "services/player/song_artwork.h"
#include "ui/parts/station_art.h"

#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

namespace radiobird::app {

namespace {

/// How MusicBrainz can reach the maker, as its rules ask of every program.
constexpr QStringView kContact = u"https://ktechpit.com";

} // namespace

RealData::RealData(core::Settings& settings)
    : m_catalogue(std::make_unique<services::catalogue::Catalogue>())
    , m_library(std::make_unique<services::library::Library>())
    , m_player(std::make_unique<services::Player>())
    , m_recorder(std::make_unique<services::Recorder>())
    , m_recordings(std::make_unique<services::RecordingsIndex>())
    , m_artwork(std::make_unique<services::SongArtwork>())
    , m_wake(std::make_unique<platform::WakeWatcher>())
{
    m_library->open();
    const QString name = QCoreApplication::applicationName();
    const QString version = QCoreApplication::applicationVersion();
    m_player->setClientName(name, version);
    m_recorder->setClientName(name, version);
    QObject::connect(m_recorder.get(), &services::Recorder::recordingFinished, m_recordings.get(),
                     &services::RecordingsIndex::add);

    // Song covers (P5) go to MusicBrainz only while "Get covers for songs" is on, for the bar
    // and for the recorded files (R2).
    m_artwork->setUserAgent(u"%1/%2 ( %3 )"_s.arg(name, version, kContact).toUtf8());
    m_artwork->setCacheFolder(
        QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).filePath(u"covers"_s));
    services::SongArtwork* artwork = m_artwork.get();
    services::Recorder* recorder = m_recorder.get();
    recorder->setArtwork(settings.songCovers() ? artwork : nullptr);
    QObject::connect(&settings, &core::Settings::songCoversChanged, recorder,
                     [recorder, artwork](bool get) { recorder->setArtwork(get ? artwork : nullptr); });

    m_catalogueAdapter = std::make_unique<CatalogueAdapter>(*m_catalogue);
    // The same file the catalogue opens by default.
    m_catalogueAdapter->setSearchFile(QDir(core::paths::dataDir()).filePath(u"catalogue.sqlite"_s));
    // Stations' logos, from the addresses the station list gives, kept in the cache.
    m_logos = std::make_unique<LogoFetcher>(QDir(core::paths::cacheDir()).filePath(u"logos"_s));
    ui::setLogos(m_logos.get());
    m_libraryAdapter = std::make_unique<LibraryAdapter>(
        *m_library, *m_catalogue, m_library->isOpen() ? m_library->connection().path() : QString());
    m_playerAdapter = std::make_unique<PlayerAdapter>(*m_player, *m_recorder, *m_catalogue, *m_libraryAdapter, settings);
    m_recordingsAdapter = std::make_unique<RecordingsAdapter>(*m_recordings, settings);
    m_playerAdapter->setArtwork(artwork);
    m_toolsAdapter =
        std::make_unique<PlayerToolsAdapter>(*m_player, *m_playerAdapter, *m_catalogue, *m_libraryAdapter, settings);
    // Settings and the welcome; the catalogue takes their rules before it starts.
    m_optionsAdapter = std::make_unique<OptionsAdapter>(settings, *m_catalogue, *m_catalogueAdapter, *m_player,
                                                        m_library->history(), *m_artwork);
    // The last station is known once the history has been read, off the window's thread.
    const bool playLast = settings.playLastStation();
    QObject::connect(
        m_libraryAdapter.get(), &ui::model::Library::historyChanged, m_playerAdapter.get(),
        [player = m_playerAdapter.get(), playLast] { player->restoreLast(playLast); }, Qt::SingleShotConnection);

    // After sleep, or when the network is back, the stream that played is fetched again (P3).
    PlayerAdapter* player = m_playerAdapter.get();
    QObject::connect(m_wake.get(), &platform::WakeWatcher::woke, player, [player] { player->wake(false); });
    QObject::connect(m_wake.get(), &platform::WakeWatcher::networkReturned, player, [player] { player->wake(true); });
    m_wake->start();
    m_catalogue->start();
}

RealData::~RealData()
{
    ui::setLogos(nullptr);
    m_playerAdapter->stop();
    m_recorder->stop();
    m_catalogue->stop();
    m_library->close();
}

} // namespace radiobird::app
