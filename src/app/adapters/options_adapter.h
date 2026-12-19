#pragma once

#include "ui/model/options.h"

#include <QHash>
#include <QTimer>

namespace radiobox::core {
class Settings;
}
namespace radiobox::services {
class Player;
class SongArtwork;
namespace catalogue {
class Catalogue;
}
namespace library {
class History;
}
} // namespace radiobox::services

namespace radiobox::app {

class CatalogueAdapter;

/// The stored choices of Settings and the welcome, on the settings file, and the services that
/// follow them: each change acts at once (the station list's daily update, the directory's
/// counting and online search, the shown rules and Home's country, song covers, how long songs
/// are kept, starting with the computer).
class OptionsAdapter : public ui::model::Options
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(OptionsAdapter)

public:
    OptionsAdapter(core::Settings& settings, services::catalogue::Catalogue& catalogue, CatalogueAdapter& stations,
                   services::Player& player, services::library::History& history, services::SongArtwork& artwork,
                   QObject* parent = nullptr);
    ~OptionsAdapter() override;

    [[nodiscard]] QVariant value(ui::model::Option option) const override;
    void setValue(ui::model::Option option, const QVariant& value) override;
    [[nodiscard]] ui::model::StationListInfo stationList() const override;
    void updateStationList() override;
    [[nodiscard]] QList<ui::model::AudioOutput> audioOutputs() const override;
    [[nodiscard]] QList<ui::model::HiddenStation> hiddenStations() const override;
    void showStation(const QString& id) override;
    [[nodiscard]] QString defaultRecordingFolder() const override;
    [[nodiscard]] QString desktopCountry() const override;

    /// The settings key an option is kept under.
    [[nodiscard]] static QStringView keyOf(ui::model::Option option);

private:
    void apply(ui::model::Option option);
    void forgetOldSongs();
    /// Starting with the computer was refused: the switch goes back off and the window says so.
    void putBackStartWithComputer();

    core::Settings& m_settings;
    services::catalogue::Catalogue& m_catalogue;
    CatalogueAdapter& m_stations;
    services::Player& m_player;
    services::library::History& m_history;
    services::SongArtwork& m_artwork;
    QHash<QString, ui::model::Option> m_options;
    QTimer m_daily;
    bool m_failed = false;
    bool m_updateAsked = false;
    int m_readSoFar = 0;
    bool m_puttingBack = false;
};

} // namespace radiobox::app
