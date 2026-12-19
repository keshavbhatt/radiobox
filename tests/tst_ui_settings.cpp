// Settings on the real settings file: each switch drawn stores its own key, and what the settings
// facade says reaches the service that acts on it at once (the station list's daily update, the
// directory's counting and online search, the shown rules, Home's country and tastes, song
// covers, the song history). Also the words of the station list's line and the hidden stations.

#include "app/adapters/catalogue_adapter.h"
#include "app/adapters/options_adapter.h"
#include "core/settings/settings.h"
#include "core/settings/settings_keys.h"
#include "platform/autostart.h"
#include "services/catalogue/catalogue.h"
#include "services/library/history.h"
#include "services/library/library.h"
#include "services/player/player.h"
#include "services/player/song_artwork.h"
#include "tk/ui/choices.h"
#include "tk/ui/fields.h"
#include "tk/ui/progress.h"
#include "tk/ui/shared.h"
#include "tk/ui/style.h"
#include "ui/look.h"
#include "ui/model/fake_options.h"
#include "ui/settings/hidden_sheet.h"
#include "ui/settings/settings_pages.h"
#include "ui/sheets/settings_sheet.h"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace Qt::StringLiterals;
using namespace radiobox;
using ui::model::Option;

class TstUiSettings : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;
    std::unique_ptr<core::Settings> m_settings;
    std::unique_ptr<services::catalogue::Catalogue> m_catalogue;
    std::unique_ptr<app::CatalogueAdapter> m_stations;
    std::unique_ptr<services::Player> m_player;
    std::unique_ptr<services::library::Library> m_library;
    std::unique_ptr<services::SongArtwork> m_artwork;
    std::unique_ptr<app::OptionsAdapter> m_options;

    [[nodiscard]] QString file() const { return m_dir.filePath(u"settings.conf"_s); }

    [[nodiscard]] QVariant stored(Option option) const
    {
        m_settings->sync();
        const QSettings disk(file(), QSettings::IniFormat);
        return disk.value(app::OptionsAdapter::keyOf(option).toString());
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        qputenv("XDG_DATA_HOME", m_dir.filePath(u"data"_s).toUtf8());
        qputenv("XDG_CONFIG_HOME", m_dir.filePath(u"config"_s).toUtf8());
        QStandardPaths::setTestModeEnabled(true);
        tk::ui::init(*qApp, ui::lookConfig());
        tk::ui::setAnimationsOff(true);
        tk::ui::setTheme(tk::ui::Theme::Dark);
    }

    void init()
    {
        QFile::remove(file());
        m_settings = std::make_unique<core::Settings>(file());
        m_catalogue = std::make_unique<services::catalogue::Catalogue>();
        m_catalogue->directory()->setServers({QUrl(u"http://127.0.0.1:9"_s)});
        m_stations = std::make_unique<app::CatalogueAdapter>(*m_catalogue);
        m_player = std::make_unique<services::Player>();
        m_library = std::make_unique<services::library::Library>();
        QVERIFY(m_library->open(m_dir.filePath(u"library.sqlite"_s)));
        m_artwork = std::make_unique<services::SongArtwork>();
        m_options = std::make_unique<app::OptionsAdapter>(*m_settings, *m_catalogue, *m_stations, *m_player,
                                                          m_library->history(), *m_artwork);
    }

    void cleanup()
    {
        m_options.reset();
        m_artwork.reset();
        m_library->close();
        m_library.reset();
        m_player.reset();
        m_stations.reset();
        m_catalogue.reset();
        m_settings.reset();
    }

    void everySwitchStoresItsKey()
    {
        tk::ui::SettingsSheet* sheet = ui::settingsSheet(
            nullptr, ui::SettingsContext{.options = m_options.get(), .catalogue = m_stations.get(), .trayAvailable = true});
        QList<tk::ui::Switch*> switches;
        for (tk::ui::Switch* s : sheet->findChildren<tk::ui::Switch*>()) {
            if (s->property("option").isValid()) {
                switches << s;
            }
        }
        // Playback 4, Recording 2, Stations 6, Desktop 5.
        QCOMPARE(switches.size(), 17);
        for (tk::ui::Switch* s : std::as_const(switches)) {
            const auto option = static_cast<Option>(s->property("option").toInt());
            const QString key = app::OptionsAdapter::keyOf(option).toString();
            s->setEnabled(true);
            const bool before = s->isChecked();
            QSignalSpy changed(m_settings.get(), &core::Settings::valueChanged);
            s->click();
            QCOMPARE(s->isChecked(), !before);
            QVERIFY2(changed.size() == 1 && changed.first().first().toString() == key, qPrintable(key));
            QVERIFY2(stored(option).isValid(), qPrintable(key));
            QCOMPARE(m_options->value(option).toBool(), !before);
            // And back: the switch follows a change made elsewhere.
            m_options->setValue(option, before);
            QCOMPARE(s->isChecked(), before);
        }
        delete sheet;
    }

    void choicesStoreTheirKeys()
    {
        tk::ui::SettingsSheet* sheet = ui::settingsSheet(
            nullptr, ui::SettingsContext{.options = m_options.get(), .catalogue = m_stations.get(), .trayAvailable = true});
        auto* keep = sheet->findChild<QComboBox*>(u"keepSongs"_s);
        QVERIFY(keep != nullptr);
        keep->setCurrentIndex(0);
        QCOMPARE(m_settings->keepSongsDays(), ui::settings::kKeepSongsChoices.at(0));
        auto* names = sheet->findChild<tk::ui::Field*>(u"nameFiles"_s);
        QVERIFY(names != nullptr);
        names->comboBox()->setCurrentIndex(1);
        QCOMPARE(m_settings->recordingNamePattern(), ui::settings::namePatterns().at(1).pattern);
        auto* buffer = sheet->findChild<tk::ui::SegmentBox*>(u"buffer"_s);
        QVERIFY(buffer != nullptr);
        buffer->setCurrent(2);
        QCOMPARE(m_settings->buffer(), core::Settings::Buffer::Long);
        auto* loudness = sheet->findChild<tk::ui::SegmentBox*>(u"startLoudness"_s);
        QVERIFY(loudness != nullptr);
        loudness->setCurrent(1);
        QVERIFY(m_settings->startAtHalfVolume());
        delete sheet;
    }

    void changesReachTheServices()
    {
        QVERIFY(m_catalogue->refreshesDaily());
        m_settings->setDailyUpdate(false);
        QVERIFY(!m_catalogue->refreshesDaily());

        QVERIFY(m_catalogue->reportsPlays());
        m_settings->setReportPlays(false);
        QVERIFY(!m_catalogue->reportsPlays());

        QVERIFY(m_catalogue->searchesOnline());
        m_settings->setSearchOnline(false);
        QVERIFY(!m_catalogue->searchesOnline());

        QVERIFY(m_stations->hidesDead());
        m_settings->setHideDead(false);
        QVERIFY(!m_stations->hidesDead());
        m_settings->setOnePerStation(false);
        QVERIFY(!m_stations->showsOnePerStation());

        m_settings->setHomeCountry(u"BR"_s);
        QCOMPARE(m_stations->homeCountryCode(), u"BR"_s);
        m_settings->setHomeCountry({});
        QCOMPARE(m_stations->homeCountryCode(), m_options->desktopCountry());

        m_settings->setTastes({u"jazz"_s, u"lofi"_s});
        QCOMPARE(m_stations->tastes(), (QStringList{u"jazz"_s, u"lofi"_s}));
    }

    void startWithTheComputerGoesBackOffWhenRefused()
    {
        // The entry cannot be written (a folder stands where it goes): the switch goes back
        // off and the window is told why, as when a Flatpak's portal says no.
        qunsetenv("FLATPAK_ID");
        const QString entry = platform::Autostart::entryPath();
        QVERIFY(!QFileInfo::exists(entry));
        QVERIFY(QDir().mkpath(entry));
        tk::ui::SettingsSheet* sheet = ui::settingsSheet(
            nullptr, ui::SettingsContext{.options = m_options.get(), .catalogue = m_stations.get(), .trayAvailable = true});
        auto* start = sheet->findChild<tk::ui::Switch*>(u"startWithComputer"_s);
        QVERIFY(start != nullptr);
        QSignalSpy problem(m_options.get(), &ui::model::Options::problem);
        start->click();
        QVERIFY(!start->isChecked());
        QVERIFY(!m_settings->startWithComputer());
        QCOMPARE(problem.size(), 1);
        QVERIFY(problem.first().first().toString().contains(u"did not allow"_s));
        QVERIFY(QDir().rmdir(entry));
        // Written this time.
        start->click();
        QVERIFY(start->isChecked());
        QVERIFY(QFileInfo::exists(entry));
        QCOMPARE(problem.size(), 1);
        start->click();
        QVERIFY(!QFileInfo::exists(entry));
        delete sheet;
    }

    void oldSongsAreForgotten()
    {
        services::library::History& history = m_library->history();
        const QDateTime now = QDateTime::currentDateTime();
        history.addSong(0, u"One"_s, u"Old"_s, u"Song"_s, now.addDays(-20).toUTC());
        history.addSong(0, u"One"_s, u"New"_s, u"Song"_s, now.addDays(-2).toUTC());
        QCOMPARE(history.songCount(), 2);
        m_settings->setKeepSongsDays(7);
        QCOMPARE(history.songCount(), 1);
    }

    void stationListWords()
    {
        const QDateTime now(QDate(2026, 12, 19), QTime(18, 0));
        QCOMPARE(ui::settings::updatedWords(QDateTime(QDate(2026, 12, 19), QTime(8, 10)), now), u"updated today at 08:10"_s);
        QCOMPARE(ui::settings::updatedWords(QDateTime(QDate(2026, 12, 18), QTime(21, 5)), now),
                 u"updated yesterday at 21:05"_s);
        QVERIFY(ui::settings::updatedWords(QDateTime(QDate(2026, 12, 1), QTime(9, 0)), now).startsWith(u"updated on "_s));
    }

    // While the list updates, a bar and the stations read so far; then a toast after Update now.
    void theListUpdateShowsItsProgress()
    {
        ui::model::FakeOptions options;
        tk::ui::SettingsSheet* sheet =
            ui::settingsSheet(nullptr, ui::SettingsContext{.options = &options, .catalogue = nullptr});
        auto* progress = sheet->findChild<tk::ui::ProgressLine*>(u"stationListProgress"_s);
        QVERIFY(progress != nullptr);
        QVERIFY(progress->isHidden());
        QSignalSpy updated(&options, &ui::model::Options::stationListUpdated);
        options.updateStationList();
        QVERIFY(!progress->isHidden());
        QCOMPARE(progress->accessibleDescription(), u"23,400 stations so far"_s);
        QVERIFY(updated.wait(5000));
        QVERIFY(progress->isHidden());
        delete sheet;
    }

    void hiddenStationsShowAgain()
    {
        ui::model::FakeOptions options;
        QCOMPARE(options.hiddenStations().size(), 2);
        ui::settings::HiddenSheet sheet(options);
        QList<QPushButton*> again = sheet.findChildren<QPushButton*>(u"showAgain"_s);
        QCOMPARE(again.size(), 2);
        again.first()->click();
        QCOMPARE(options.hiddenStations().size(), 1);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCOMPARE(sheet.findChildren<QPushButton*>(u"showAgain"_s).size(), 1);
    }

    void fakeSettingsShowEveryPage()
    {
        ui::model::FakeOptions options;
        tk::ui::SettingsSheet* sheet =
            ui::settingsSheet(nullptr, ui::SettingsContext{.options = &options, .catalogue = nullptr});
        QCOMPARE(sheet->pageCount(), 6);
        // No tray: closing quits, so the tray's switches cannot be turned on.
        delete sheet;
        sheet = ui::settingsSheet(nullptr,
                                  ui::SettingsContext{.options = &options, .catalogue = nullptr, .trayAvailable = false});
        for (tk::ui::Switch* s : sheet->findChildren<tk::ui::Switch*>()) {
            const auto option = static_cast<Option>(s->property("option").toInt());
            if (option == Option::CloseToTray || option == Option::StartInTray) {
                QVERIFY(!s->isEnabled());
            }
        }
        delete sheet;
    }
};

QTEST_MAIN(TstUiSettings)
#include "tst_ui_settings.moc"
