#include "app/adapters/real_data.h"

#include "app/adapters/catalogue_adapter.h"
#include "app/adapters/library_adapter.h"
#include "app/adapters/player_adapter.h"
#include "core/settings/settings.h"
#include "services/catalogue/catalogue.h"
#include "services/library/library.h"
#include "services/player/player.h"
#include "services/player/recorder.h"
#include "services/player/recordings_index.h"

#include <QCoreApplication>

namespace radiobird::app {

RealData::RealData(core::Settings& settings)
    : m_catalogue(std::make_unique<services::catalogue::Catalogue>())
    , m_library(std::make_unique<services::library::Library>())
    , m_player(std::make_unique<services::Player>())
    , m_recorder(std::make_unique<services::Recorder>())
    , m_recordings(std::make_unique<services::RecordingsIndex>())
{
    m_library->open();
    m_recordings->load();
    const QString name = QCoreApplication::applicationName();
    const QString version = QCoreApplication::applicationVersion();
    m_player->setClientName(name, version);
    m_recorder->setClientName(name, version);
    QObject::connect(m_recorder.get(), &services::Recorder::recordingFinished, m_recordings.get(),
                     &services::RecordingsIndex::add);

    m_catalogueAdapter = std::make_unique<CatalogueAdapter>(*m_catalogue);
    m_libraryAdapter = std::make_unique<LibraryAdapter>(*m_library, *m_catalogue);
    m_playerAdapter = std::make_unique<PlayerAdapter>(*m_player, *m_recorder, *m_catalogue, *m_libraryAdapter, settings);
    m_playerAdapter->restoreLast();
    m_catalogue->start();
}

RealData::~RealData()
{
    m_playerAdapter->stop();
    m_recorder->stop();
    m_catalogue->stop();
    m_library->close();
}

} // namespace radiobird::app
