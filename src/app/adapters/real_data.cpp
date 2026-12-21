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
#include <QFileInfo>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace radiobox::app {

namespace {

/// How MusicBrainz can reach the maker, as its rules ask of every program.
constexpr QStringView kContact = u"https://ktechpit.com";

QString tr(const char* text)
{
    return QCoreApplication::translate("radiobox::app::RealData", text);
}

/// What the listener is told when the library file could not be used as it was.
QString libraryProblem(const services::library::Library::Problem& problem)
{
    using core::db::Trouble;
    switch (problem.trouble) {
    case Trouble::Damaged:
        return QCoreApplication::translate("radiobox::app::RealData", "Your favourites and history could not be read: the file was damaged. Radiobox started a new "
                  "one and kept the old file as %1. A backup can be brought back with Import in Favourites.")
            .arg(QFileInfo(problem.keptAs).fileName());
    case Trouble::Newer:
        return QCoreApplication::translate("radiobox::app::RealData", "Your favourites were saved by a newer Radiobox. Update Radiobox to see them. Until then, what "
                  "you change here is not kept.");
    case Trouble::Busy:
        return QCoreApplication::translate("radiobox::app::RealData", "Your favourites are in use by another program. Close it and start Radiobox again. Until then, "
                  "what you change here is not kept.");
    case Trouble::Unwritable:
        return QCoreApplication::translate("radiobox::app::RealData", "Radiobox cannot save in %1, so what you change is not kept. Check that the folder is yours and "
                  "that the disk has room.")
            .arg(QDir::toNativeSeparators(QFileInfo(problem.file).absolutePath()));
    case Trouble::None:
        break;
    }
    return {};
}

QString catalogueProblem(core::db::Trouble trouble)
{
    using core::db::Trouble;
    switch (trouble) {
    case Trouble::Damaged:
    case Trouble::Newer:
        return QCoreApplication::translate("radiobox::app::RealData", "The station list on this computer could not be read and was made again. Stations you hid "
                  "show again.");
    case Trouble::Busy:
        return QCoreApplication::translate("radiobox::app::RealData", "The station list is in use by another program, so Radiobox uses a copy of its own until it "
                  "is closed.");
    case Trouble::Unwritable:
    case Trouble::None:
        break;
    }
    return {};
}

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
    // "radiobox" also for a profile: its name stays on this computer.
    const QString name = QCoreApplication::applicationName().section(u'-', 0, 0);
    const QString version = QCoreApplication::applicationVersion();
    m_player->setClientName(name, version);
    m_recorder->setClientName(name, version);
    QObject::connect(m_recorder.get(), &services::Recorder::recordingFinished, m_recordings.get(),
                     &services::RecordingsIndex::add);

    // Song covers (P5) are asked for (MusicBrainz, then iTunes and Deezer) only while "Get covers for songs" is on, for the bar
    // and for the recorded files (R2).
    m_artwork->setUserAgent(u"%1/%2 ( %3 )"_s.arg(name, version, kContact).toUtf8());
    const QString covers = QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)).filePath(u"covers"_s);
    m_artwork->setCacheFolder(covers);
    services::SongArtwork* artwork = m_artwork.get();
    services::Recorder* recorder = m_recorder.get();
    recorder->setArtwork(settings.songCovers() ? artwork : nullptr);
    QObject::connect(&settings, &core::Settings::songCoversChanged, recorder,
                     [recorder, artwork](bool get) { recorder->setArtwork(get ? artwork : nullptr); });

    m_catalogueAdapter = std::make_unique<CatalogueAdapter>(*m_catalogue);
    // The same file the catalogue opens by default.
    m_catalogueAdapter->setSearchFile(QDir(core::paths::dataDir()).filePath(u"catalogue.sqlite"_s));
    // Stations' logos, from the addresses the station list gives, kept in the cache. Until
    // 2026-12-21 they were kept at 192 px in "logos": fetched again at the larger size, in a
    // folder of their own, and the old one goes.
    const QString cache = core::paths::cacheDir();
    QThreadPool::globalInstance()->start([old = QDir(cache).filePath(u"logos"_s)] { QDir(old).removeRecursively(); });
    m_logos = std::make_unique<LogoFetcher>(QDir(cache).filePath(u"station-logos"_s));
    ui::setLogos(m_logos.get());
    m_libraryAdapter = std::make_unique<LibraryAdapter>(
        *m_library, *m_catalogue, m_library->isOpen() ? m_library->connection().path() : QString());
    m_libraryAdapter->setSettings(&settings);
    m_libraryAdapter->setPictureFolder(QDir(core::paths::dataDir()).filePath(u"pictures"_s));
    m_libraryAdapter->setCoverFolder(covers);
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
    // The clocks are read only while a wake would fetch a stream again.
    const auto clocksFor = [](services::Player::State state) {
        return PlayerAdapter::wakeStep(state, false) != PlayerAdapter::WakeStep::Nothing;
    };
    m_wake->setClocksWanted(clocksFor(m_player->state()));
    QObject::connect(m_player.get(), &services::Player::stateChanged, m_wake.get(),
                     [wake = m_wake.get(), clocksFor](services::Player::State state) {
                         wake->setClocksWanted(clocksFor(state));
                     });
    m_wake->start();

    // Recordings a run that ended abruptly left unfinished get their names and their place.
    QStringList recovered;
    for (const services::RecordingInfo& info :
         services::recordingfile::recoverLeftovers(recordingFolder(settings))) {
        m_recordings->add(info);
        recovered << QFileInfo(info.path).fileName();
    }
    if (!recovered.isEmpty()) {
        const QString text = recovered.size() == 1
                                 ? tr("A recording was cut off when Radiobox last ended. It is in Recordings as %1.")
                                       .arg(recovered.first())
                                 : tr("%1 recordings were cut off when Radiobox last ended. They are in Recordings.")
                                       .arg(recovered.size());
        QTimer::singleShot(0, m_playerAdapter.get(),
                           [adapter = m_playerAdapter.get(), text] { Q_EMIT adapter->problem(text); });
    }

    // What could not be used as it was is said once the window is there to show it.
    if (const QString text = libraryProblem(m_library->problem()); !text.isEmpty()) {
        QTimer::singleShot(0, m_libraryAdapter.get(),
                           [adapter = m_libraryAdapter.get(), text] { Q_EMIT adapter->problem(text); });
    }
    const bool libraryUnwritable = m_library->problem().trouble == core::db::Trouble::Unwritable;
    QObject::connect(m_catalogue.get(), &services::catalogue::Catalogue::trouble, m_catalogueAdapter.get(),
                     [adapter = m_catalogueAdapter.get(), libraryUnwritable](int trouble) {
                         const auto kind = static_cast<core::db::Trouble>(trouble);
                         QString text = catalogueProblem(kind);
                         if (kind == core::db::Trouble::Unwritable && !libraryUnwritable) {
                             text = tr("Radiobox cannot save the station list in %1. Check that the folder is yours "
                                       "and that the disk has room, then start Radiobox again.")
                                        .arg(QDir::toNativeSeparators(core::paths::dataDir()));
                         }
                         if (!text.isEmpty()) {
                             Q_EMIT adapter->problem(text);
                         }
                     });
    m_catalogue->start();
}

RealData::~RealData()
{
    ui::setLogos(nullptr);
    m_playerAdapter->stop();
    // A recording is closed properly, its last song named and tagged, before the app goes.
    m_recorder->stopAndWait(5000);
    m_catalogue->stop();
    m_library->close();
}

} // namespace radiobox::app
