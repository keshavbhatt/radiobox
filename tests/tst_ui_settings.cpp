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
#include "ui/parts/accent_swatches.h"
#include "ui/parts/text_lines.h"
#include "ui/settings/hidden_sheet.h"
#include "ui/settings/settings_pages.h"
#include "ui/sheets/settings_sheet.h"

#include <QAbstractButton>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QLocale>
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
        // The tests' clock and words are India's in English, as main() makes them there, on
        // every system: Windows takes both from its own settings, not from LANG.
        QLocale::setDefault(QLocale(u"en_IN"_s));
        ui::setClockLocale(QLocale(u"en_IN"_s));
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
        // Playback 4, Recording 2, Stations 6, Desktop 5 (3 on Windows: FEATURES W1), Appearance 2
        // (the backdrop on Now playing and the player in the cover's colours, both on at first: owner,
        // 2026-12-21).
#ifdef Q_OS_WIN
        QCOMPARE(switches.size(), 17);
#else
        QCOMPARE(switches.size(), 19);
#endif
        auto* backdrop = sheet->findChild<tk::ui::Switch*>(u"backdrop"_s);
        QVERIFY(backdrop != nullptr && backdrop->isChecked());
        auto* coverAccent = sheet->findChild<tk::ui::Switch*>(u"coverAccent"_s);
        QVERIFY(coverAccent != nullptr && coverAccent->isChecked());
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

    // Settings, Appearance: eight accent colours, Robin first and chosen at first. A click
    // recolours the app at once and is stored; the next start takes it from the settings file.
    void theAccentColourIsChosenAndKept()
    {
        tk::ui::SettingsSheet* sheet = ui::settingsSheet(
            nullptr, ui::SettingsContext{.options = m_options.get(), .catalogue = m_stations.get(), .trayAvailable = true});
        auto* swatches = sheet->findChild<ui::AccentSwatches*>(u"accentColours"_s);
        QVERIFY(swatches != nullptr);
        QCOMPARE(swatches->accessibleName(), u"Accent colour"_s);
        const QList<QAbstractButton*> each = swatches->swatches();
        QCOMPARE(each.size(), 8);
        QStringList names;
        for (const QAbstractButton* swatch : each) {
            names << swatch->accessibleName();
            QVERIFY(!swatch->toolTip().isEmpty());
        }
        QCOMPARE(names, (QStringList{u"Robin"_s, u"Amber"_s, u"Green"_s, u"Teal"_s, u"Blue"_s, u"Purple"_s,
                                     u"Pink"_s, u"Slate"_s}));
        QVERIFY(each.first()->isChecked());
        QCOMPARE(m_options->value(Option::Accent).toString(), u"robin"_s);
        const QColor robin = tk::ui::tokens().accentStrong;

        each.at(4)->click();
        QVERIFY(each.at(4)->isChecked());
        QVERIFY(!each.first()->isChecked());
        QCOMPARE(stored(Option::Accent).toString(), u"blue"_s);
        QCOMPARE(ui::currentAccent(), u"blue"_s);
        QVERIFY(tk::ui::tokens().accentStrong != robin);
        // Errors stay red in every colour, and text on a main button stays readable.
        for (const ui::Accent& accent : ui::accents()) {
            ui::setAccent(accent.key);
            for (const tk::ui::Theme theme : {tk::ui::Theme::Light, tk::ui::Theme::Dark}) {
                tk::ui::setTheme(theme);
                QVERIFY2(tk::ui::contrast(tk::ui::tokens().accentText, tk::ui::tokens().accentStrong) >= 4.5,
                         qPrintable(accent.key));
                QVERIFY2(tk::ui::tokens().danger.hueF() < 0.08F || tk::ui::tokens().danger.hueF() > 0.95F,
                         qPrintable(accent.key));
            }
        }
        tk::ui::setTheme(tk::ui::Theme::Dark);
        // Changed elsewhere, the swatches follow; an unknown name is Robin.
        m_options->setValue(Option::Accent, u"teal"_s);
        QVERIFY(each.at(3)->isChecked());
        QCOMPARE(ui::accentIndex(u"nonsense"_s), 0);
        ui::setAccent(u"robin"_s);
        QCOMPARE(tk::ui::tokens().accentStrong, robin);
        delete sheet;
    }

    // Keys that work in every app wait until after version 1 (owner, 2026-12-20): Settings does
    // not show a section for them.
    void noKeysForEveryAppYet()
    {
        tk::ui::SettingsSheet* sheet = ui::settingsSheet(
            nullptr, ui::SettingsContext{.options = m_options.get(), .catalogue = m_stations.get(), .trayAvailable = true});
        for (const QLabel* label : sheet->findChildren<QLabel*>()) {
            QVERIFY2(!label->text().contains(u"every app"_s), qPrintable(label->text()));
        }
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
#ifdef Q_OS_WIN
        QSKIP("Not offered on Windows yet (FEATURES W1)");
#endif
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
        QCOMPARE(ui::settings::updatedWords(QDateTime(QDate(2026, 12, 19), QTime(8, 10)), now), u"updated today at 8:10\u202fam"_s);
        QCOMPARE(ui::settings::updatedWords(QDateTime(QDate(2026, 12, 18), QTime(21, 5)), now),
                 u"updated yesterday at 9:05\u202fpm"_s);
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
