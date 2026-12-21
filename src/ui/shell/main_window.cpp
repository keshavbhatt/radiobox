#include "ui/shell/main_window.h"

#include "tk/ui/buttons.h"
#include "tk/ui/fields.h"
#include "tk/ui/overlays.h"
#include "tk/ui/shared.h"
#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "tk/ui/text.h"
#include "ui/model/options.h"
#include "ui/model/sources.h"
#include "ui/pages/browse_page.h"
#include "ui/pages/favourites_page.h"
#include "ui/pages/history_page.h"
#include "ui/pages/home_page.h"
#include "ui/pages/recordings_page.h"
#include "ui/pages/results_page.h"
#include "ui/parts/menus.h"
#include "ui/player/cover_accent.h"
#include "ui/player/now_playing_page.h"
#include "ui/player/player_screens.h"
#include "ui/sheets/station_sheet.h"
#include "ui/sheets/transfer_sheets.h"
#include "ui/shell/desk.h"
#include "ui/shell/ground.h"
#include "ui/shell/page_motion.h"
#include "ui/shell/playing_bar.h"
#include "ui/shell/reading_order.h"
#include "ui/shell/shortcuts.h"
#include "ui/shell/top_bar.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QClipboard>
#include <QCursor>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QShortcut>
#include <QStandardPaths>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace {

/// Keeps a toast up until the listener puts it away.
class ToastStays : public QObject
{
public:
    using QObject::QObject;
    /// Stops the timer of the place that shows the toast.
    static void stop(QWidget* toast)
    {
        if (QWidget* host = toast->parentWidget()) {
            for (QTimer* timer : host->findChildren<QTimer*>(Qt::FindDirectChildrenOnly)) {
                timer->stop();
            }
        }
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::ParentChange || event->type() == QEvent::Show) {
            stop(static_cast<QWidget*>(watched));
        }
        return false;
    }
};

} // namespace

namespace radiobox::ui {

namespace {

/// The count the search field offers: none while the list is set up, when it is only a part.
int shownCount(const model::Catalogue& catalogue)
{
    return catalogue.isSettingUp() ? 0 : catalogue.stationCount();
}

/// Below this many px of window at the user's text size, the window folds its words away.
constexpr int kNarrowBelow = 1000;
/// The pages keep this much height at the base text size, a row of cards or a sheet's first
/// fields: below it the window stops getting lower.
constexpr int kLeastPagesHigh = 380;
constexpr int kTrailLength = 32;

} // namespace

MainWindow::MainWindow(const Sources& sources, QWidget* parent)
    : QWidget(parent)
    , m_catalogue(sources.catalogue)
    , m_library(sources.library)
    , m_player(sources.player)
    , m_rail(new Rail(u"Radiobox"_s, u"radio"_s, this))
    , m_top(nullptr)
    , m_pages(new QStackedWidget(this))
    , m_home(new HomePage(m_catalogue, m_library, m_pages))
    , m_browse(new BrowsePage(m_catalogue, m_pages))
    , m_favourites(new FavouritesPage(m_library, m_pages))
    , m_history(new HistoryPage(m_library, sources.player, m_pages))
    , m_recordingsPage(new RecordingsPage(sources.recordings, sources.player, m_pages))
    , m_recordings(sources.recordings)
    , m_results(new ResultsPage(m_catalogue, m_library, m_pages))
    , m_bar(new PlayingBar(this))
{
    setObjectName(u"mainWindow"_s);
    setWindowTitle(u"Radiobox"_s);

    const QList<std::pair<QString, QString>> places{{u"house"_s, tr("Home")},
                                                    {u"compass"_s, tr("Browse")},
                                                    {u"heart"_s, tr("Favourites")},
                                                    {u"list-music"_s, tr("History")},
                                                    {u"disc-3"_s, tr("Recordings")}};
    for (const auto& [icon, name] : places) {
        QAbstractButton* place = m_rail->addPlace(icon, name);
        m_places << place;
        // Ctrl+1 to Ctrl+9 play the presets in this app, so the places go without them.
        place->setShortcut({});
        place->setToolTip(tk::ui::plainTip(name));
    }
    m_rail->addStretch();
    QAbstractButton* settings = m_rail->addAction(u"settings"_s, tr("Settings"));
    settings->setToolTip(tipWithKey(tr("Settings"), QKeySequence(Qt::CTRL | Qt::Key_Comma)));

    m_pages->addWidget(m_home);
    m_pages->addWidget(m_browse);
    m_pages->addWidget(m_favourites);
    m_pages->addWidget(m_history);
    m_pages->addWidget(m_recordingsPage);
    m_screens = new player::PlayerScreens(*this, sources);
    player::NowPlayingPage* nowPlaying = m_screens->nowPlaying(m_pages);
    m_pages->addWidget(nowPlaying);
    m_pages->addWidget(m_results);

    auto* ground = new Ground(this);
    m_ground = ground;
    // Now playing's backdrop fills the main side, behind the top bar too, while it is open.
    ground->setBackdrop(nowPlaying->backdrop());
    // Only when chosen in Settings, Appearance (owner, 2026-12-21: off unless chosen).
    if (model::Options* options = sources.options; options != nullptr) {
        nowPlaying->setCoverColours(options->value(model::Option::CoverColours).toBool());
        // The player in the cover's colours, the rest of the app in its own (owner, 2026-12-21).
        player::CoverAccent* accent = m_screens->coverAccent();
        accent->setEnabled(options->value(model::Option::CoverAccent).toBool());
        connect(options, &model::Options::changed, nowPlaying, [options, nowPlaying, accent](model::Option option) {
            if (option == model::Option::CoverColours) {
                nowPlaying->setCoverColours(options->value(option).toBool());
            } else if (option == model::Option::CoverAccent) {
                accent->setEnabled(options->value(option).toBool());
            }
        });
    }
    m_top = new TopBar(shownCount(m_catalogue), ground);
    auto* main = new QVBoxLayout(ground);
    main->setContentsMargins(0, 0, 0, 0);
    main->setSpacing(0);
    main->addWidget(m_top);
    main->addWidget(m_pages, 1);
    const auto keepRoom = [this] {
        // Never more than half a low screen, so the window still fits on it.
        const int screenHigh = screen() != nullptr ? screen()->availableGeometry().height() : 0;
        m_pages->setMinimumHeight(screenHigh > 0 ? std::min(scaled(kLeastPagesHigh), screenHigh / 2)
                                                 : scaled(kLeastPagesHigh));
    };
    keepRoom();
    connect(notifier(), &StyleNotifier::scaleChanged, this, keepRoom);

    auto* top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->setSpacing(0);
    top->addWidget(m_rail);
    top->addWidget(ground, 1);
    auto* column = new QVBoxLayout(this);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    column->addLayout(top, 1);
    column->addWidget(m_bar);

    connect(m_rail, &Rail::placeClicked, this, &MainWindow::openPlace);
    connect(settings, &QAbstractButton::clicked, this, &MainWindow::openSettings);
    connect(m_top, &TopBar::menuRequested, this, &MainWindow::openMainMenu);
    connect(m_top, &TopBar::backRequested, this, &MainWindow::goBack);
    connect(nowPlaying, &player::NowPlayingPage::backRequested, this, &MainWindow::goBack);
    // Show all beside the earlier songs: History's songs, only that station's; Back returns.
    connect(nowPlaying, &player::NowPlayingPage::allSongsRequested, this, [this](const model::Station& station) {
        m_history->showStation(station);
        openPlace(History);
    });
    connect(m_home, &HomePage::playRequested, &m_player, &model::Player::play);
    connect(m_home, &HomePage::stationMenuRequested, this, &MainWindow::openStationMenu);
    // Show all under Recently played: the stations played, whichever list History showed last.
    connect(m_home, &HomePage::historyRequested, this, [this] {
        m_history->setView(HistoryPage::View::Stations);
        openPlace(History);
    });
    connect(m_home, &HomePage::favouritesRequested, this, [this] { openPlace(Favourites); });
    connect(m_home, &HomePage::browseRequested, this, [this] { openPlace(Browse); });
    connect(m_home, &HomePage::listRequested, this, &MainWindow::openResults);
    connect(m_home, &HomePage::styleRequested, this, [this](const QString& style) {
        model::SearchQuery query;
        query.style = style.toLower();
        openResults(query);
    });
    connect(&m_library, &model::Library::favouritesChanged, this, &MainWindow::showState);
    connect(&m_catalogue, &model::Catalogue::changed, this, [this] { m_top->setStationCount(shownCount(m_catalogue)); });
    connect(&m_catalogue, &model::Catalogue::problem, this, [this](const QString& text) { showProblem(text); });
    // A vote went to radio-browser.info and showed nothing; now it says how it went.
    connect(&m_catalogue, &model::Catalogue::voteAnswered, this, [this](const QString& name, bool ok, bool answered) {
        if (ok) {
            toast(tr("Voted for %1.").arg(name));
        } else if (answered) {
            toast(tr("Your vote for %1 was not counted. radio-browser.info takes one vote for a station every 10 "
                     "minutes.")
                      .arg(name));
        } else {
            showProblem(tr("Could not vote for %1: radio-browser.info did not answer.").arg(name));
        }
    });
    connect(&m_library, &model::Library::problem, this, [this](const QString& text) { showProblem(text); });
    connect(&m_player, &model::Player::problem, this, [this](const QString& text) { showProblem(text); });
    connect(&m_player, &model::Player::recordingSaved, this, &MainWindow::sayRecordingSaved);
    connect(&m_player, &model::Player::recordingKeptNothing, this, [this](const QString& station) {
        showProblem(tr("Recording of %1 stopped. Nothing was saved: no song started from its beginning while "
                       "recording.")
                        .arg(station),
                    tr("Recording settings"), [this] { openSettings(1); });
    });
    wireBar();
    wireBrowse();
    wireFavourites();
    wireHistory();
    buildShortcuts();
    showState();
    fitWidth();
    // Last, so that it finds every button whose key the shortcut table sets.
    m_desk = new Desk(*this, sources);
}

MainWindow::~MainWindow() = default;

void MainWindow::wireBar()
{
    connect(&m_player, &model::Player::stateChanged, this, &MainWindow::showState);
    connect(m_bar, &PlayingBar::playOrStopRequested, &m_player, &model::Player::playOrStop);
    connect(m_bar, &PlayingBar::previousRequested, &m_player, &model::Player::playPreviousFavourite);
    connect(m_bar, &PlayingBar::nextRequested, &m_player, &model::Player::playNextFavourite);
    connect(m_bar, &PlayingBar::retryRequested, &m_player, &model::Player::retry);
    connect(m_bar, &PlayingBar::recordingToggled, &m_player, &model::Player::setRecording);
    connect(m_bar, &PlayingBar::mutedToggled, &m_player, &model::Player::setMuted);
    connect(m_bar, &PlayingBar::volumeChanged, &m_player, &model::Player::setVolume);
    connect(m_bar, &PlayingBar::nowPlayingRequested, this, &MainWindow::toggleNowPlaying);
    // As every other heart: a removal says so, with Undo.
    connect(m_bar, &PlayingBar::favouriteToggled, this,
            [this](bool favourite) { changeFavourite(m_player.state().station, favourite); });
}

void MainWindow::wireBrowse()
{
    connect(m_top, &TopBar::searchChanged, this, &MainWindow::search);
    connect(m_browse, &BrowsePage::playRequested, &m_player, &model::Player::play);
    connect(m_browse, &BrowsePage::stationMenuRequested, this, &MainWindow::openStationMenu);
    connect(m_browse, &BrowsePage::choiceRequested, this,
            [this](model::ChoiceKind kind, const QString& key, const QString& /*label*/) {
                model::SearchQuery query;
                switch (kind) {
                case model::ChoiceKind::Country:
                    query.country = key;
                    break;
                case model::ChoiceKind::Language:
                    query.language = key;
                    break;
                case model::ChoiceKind::Style:
                    query.style = key;
                    break;
                case model::ChoiceKind::Format:
                    query.format = key;
                    break;
                }
                openResults(query);
            });
    connect(m_browse, &BrowsePage::allRequested, this, [this](model::ChoiceKind kind) {
        openResults({});
        QTimer::singleShot(0, m_results, [this, kind] { m_results->openChoices(kind); });
    });
    connect(m_browse, &BrowsePage::topVotedRequested, this, [this] {
        model::SearchQuery query;
        query.sort = model::Sort::Votes;
        openResults(query);
    });
    connect(m_results, &ResultsPage::playRequested, &m_player, &model::Player::play);
    connect(m_results, &ResultsPage::stationMenuRequested, this, &MainWindow::openStationMenu);
    connect(m_results, &ResultsPage::favouriteChangeRequested, this, &MainWindow::changeFavourite);
    connect(m_results, &ResultsPage::suggestionChosen, this, [this](const QString& text) {
        m_top->search()->setText(text);
    });
}

void MainWindow::wireHistory()
{
    connect(m_history, &HistoryPage::playRequested, this, [this](const model::Station& s) { m_player.play(s); });
    connect(m_history, &HistoryPage::stationMenuRequested, this, &MainWindow::openStationMenu);
    connect(m_history, &HistoryPage::favouriteChangeRequested, this, &MainWindow::changeFavourite);
    connect(m_history, &HistoryPage::browseRequested, this, [this] { openPlace(Browse); });
    connect(m_history, &HistoryPage::copyRequested, this, [this](const model::Song& song) {
        QGuiApplication::clipboard()->setText(song.line());
        toast(tr("Copied %1.").arg(song.line()));
    });
    connect(m_history, &HistoryPage::searchWebRequested, this, [](const model::Song& song) {
        QUrl search(u"https://duckduckgo.com/"_s);
        search.setQuery(u"q="_s + QString::fromLatin1(QUrl::toPercentEncoding(song.line())));
        QDesktopServices::openUrl(search);
    });
    connect(m_history, &HistoryPage::exportRequested, this, &MainWindow::exportSongs);
    connect(m_history, &HistoryPage::clearSongsRequested, this, [this] {
        confirmDestructive(sheetHost(), tr("Clear the song history?"),
                           tr("The songs heard are forgotten. Recordings and favourites stay."), tr("Clear history"),
                           [this] { m_library.clearSongHistory(); });
    });
    connect(m_history, &HistoryPage::clearStationsRequested, this, [this] {
        confirmDestructive(sheetHost(), tr("Clear the station history?"),
                           tr("The stations played are forgotten. Favourites stay."), tr("Clear history"),
                           [this] { m_library.clearStationHistory(); });
    });

    connect(m_recordingsPage, &RecordingsPage::playRequested, this,
            [](const QString& path) { QDesktopServices::openUrl(QUrl::fromLocalFile(path)); });
    connect(m_recordingsPage, &RecordingsPage::showRequested, this, [](const QString& path) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
    });
    connect(m_recordingsPage, &RecordingsPage::openFolderRequested, this, [](const QString& folder) {
        QDir().mkpath(folder);
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    });
    connect(m_recordingsPage, &RecordingsPage::removeRequested, this, &MainWindow::removeRecording);
    connect(m_recordingsPage, &RecordingsPage::stopRecordingRequested, this, [this] { m_player.setRecording(false); });
    connect(m_recordingsPage, &RecordingsPage::settingsRequested, this, [this] { openSettings(1); });
    connect(m_recordingsPage, &RecordingsPage::nowPlayingRequested, this, [this] { openPlace(NowPlaying); });
}

void MainWindow::exportSongs()
{
    const QString start = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                              .filePath(u"radiobox-songs.txt"_s);
    QString kind;
    const QString search = m_history->exportSearch();
    const QString station = m_history->exportStation();
    const QString path = QFileDialog::getSaveFileName(this, titleWithApp(m_history->exportTitle()), start,
                                                      tr("Text (*.txt);;CSV (*.csv)"), &kind);
    if (path.isEmpty()) {
        return;
    }
    const bool csv = path.endsWith(u".csv"_s, Qt::CaseInsensitive) || kind.startsWith(u"CSV"_s);
    const model::TransferResult result = m_library.exportSongs(path, csv, search, station);
    if (!result.ok()) {
        toast(tr("Could not save the file: %1").arg(result.error));
        return;
    }
    const QString name = QFileInfo(path).fileName();
    toast(tr("Saved %Ln song(s) as %1.", nullptr, result.count).arg(name),
          tr("Show in folder"),
          [path] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath())); });
}

void MainWindow::removeRecording(const QString& path)
{
    if (m_recordings == nullptr) {
        return;
    }
    const QString name = QFileInfo(path).fileName();
    if (!m_recordings->remove(path)) {
        toast(tr("Could not delete %1.").arg(name));
        return;
    }
    toast(tr("Deleted %1.").arg(name), tr("Undo"), [this] { m_recordings->undoRemove(); });
}

void MainWindow::wireFavourites()
{
    connect(m_favourites, &FavouritesPage::playRequested, &m_player, &model::Player::play);
    connect(m_favourites, &FavouritesPage::stationMenuRequested, this, &MainWindow::openFavouriteMenu);
    connect(m_favourites, &FavouritesPage::favouriteChangeRequested, this, &MainWindow::changeFavourite);
    connect(m_favourites, &FavouritesPage::browseRequested, this, [this] { openPlace(Browse); });
    connect(m_favourites, &FavouritesPage::newFolderRequested, this, [this] { askNewFolder(); });
    connect(m_favourites, &FavouritesPage::renameFolderRequested, this, &MainWindow::askRenameFolder);
    connect(m_favourites, &FavouritesPage::deleteFolderRequested, this, &MainWindow::askDeleteFolder);
    connect(m_top, &TopBar::addStationRequested, this, &MainWindow::openAddStation);
    connect(m_favourites, &FavouritesPage::importRequested, this, &MainWindow::openImport);
    connect(m_favourites, &FavouritesPage::exportRequested, this, &MainWindow::openExport);
    connect(m_results, &ResultsPage::addStationRequested, this, &MainWindow::openAddStation);
}

ImportSheet* MainWindow::openImport()
{
    auto* sheet = new ImportSheet(m_library, this);
    connect(sheet, &ImportSheet::chosen, this, [this, sheet](const QString& path, const QString& app) {
        sheet->finish(true);
        openImportRead(path, app);
    });
    sheet->open(sheetHost());
    return sheet;
}

ImportReadSheet* MainWindow::openImportRead(const QString& path, const QString& app)
{
    auto* sheet = new ImportReadSheet(m_library, m_library.readImport(path, app), this);
    connect(sheet, &ImportReadSheet::imported, this,
            [this](const model::TransferResult& result, const QString& folderName) {
                if (!result.ok()) {
                    toast(tr("Nothing was imported: %1").arg(result.error));
                    return;
                }
                openPlace(Favourites);
                m_favourites->openFolder(result.folderId);
                if (result.restored) {
                    //: Followed by "214 songs" in "Restored the backup: 12 favourites and 214 songs."
                    const QString favourites = tr("%Ln favourite(s)", nullptr, result.count);
                    const QString songs = tr("%Ln song(s)", nullptr, result.songs);
                    //: %1 is "12 favourites", %2 is "214 songs".
                    toast(tr("Restored the backup: %1 and %2. Its settings apply from the next start.")
                              .arg(favourites, songs));
                } else if (folderName.isEmpty()) {
                    toast(tr("Imported %Ln station(s).", nullptr, result.count));
                } else {
                    //: %1 is the name of a folder of favourites.
                    toast(tr("Imported %Ln station(s) into %1.", nullptr, result.count).arg(folderName));
                }
            });
    sheet->open(sheetHost());
    return sheet;
}

ExportSheet* MainWindow::openExport()
{
    auto* sheet = new ExportSheet(m_library, this);
    connect(sheet, &ExportSheet::saved, this, [this](const model::TransferResult& result, const QString& path, bool backup) {
        const QString name = QFileInfo(path).fileName();
        const QString words = backup ? tr("Saved a full backup as %1.").arg(name)
                                     : tr("Saved %Ln favourite(s) as %1.", nullptr, result.count).arg(name);
        toast(words, tr("Show in folder"),
              [path] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath())); });
    });
    sheet->open(sheetHost());
    return sheet;
}

StationSheet* MainWindow::openAddStation()
{
    auto* sheet = new StationSheet(m_library, this);
    connect(sheet, &StationSheet::added, this, [this](const model::Station& station) {
        openPlace(Favourites);
        m_favourites->openFolder(station.folderId);
        m_favourites->reveal(station.id);
        toast(tr("Added %1 to Favourites.").arg(station.name), tr("Play"),
              [this, station] { m_player.play(station); });
    });
    sheet->open(sheetHost());
    sheet->address()->setFocus(Qt::OtherFocusReason);
    return sheet;
}

StationSheet* MainWindow::openEditStation(const model::Station& station)
{
    model::Station kept = station;
    // The favourite as the library keeps it: its folder and loudness.
    for (const model::Station& f : m_library.favourites()) {
        if (f.id == station.id) {
            kept = f;
        }
    }
    auto* sheet = new StationSheet(m_library, kept, this);
    connect(sheet, &StationSheet::removed, this, [this](const model::Station& gone) {
        if (!gone.own) {
            toast(tr("Removed %1 from Favourites.").arg(gone.name), tr("Undo"),
                  [this, gone] { m_library.undoRemove(gone); });
        }
    });
    sheet->open(sheetHost());
    sheet->name()->setFocus(Qt::OtherFocusReason);
    return sheet;
}

void MainWindow::askNewFolder(const model::Station& station)
{
    auto* sheet = new Sheet(tr("New folder"), this);
    auto* name = new Field(tr("Name"), new QLineEdit(sheet), sheet);
    sheet->body()->addWidget(name);
    const FootButtons foot = sheet->setFoot(tr("Make folder"));
    const auto fit = [sheet, primary = foot.primary](const QString& text) {
        const bool named = !text.trimmed().isEmpty();
        primary->setEnabled(named);
        sheet->setFootLine(State::Note, named ? QString() : tr("Type a name first."));
    };
    fit({});
    connect(name->lineEdit(), &QLineEdit::textChanged, foot.primary, fit);
    connect(foot.primary, &QPushButton::clicked, sheet, [this, sheet, name, station] {
        const QString id = m_library.addFolder(name->lineEdit()->text().trimmed());
        if (!id.isEmpty() && station.isValid()) {
            if (!m_library.isFavourite(station.id)) {
                m_library.setFavourite(station, true);
            }
            m_library.moveToFolder(station, id);
        }
        sheet->finish(true);
        if (!id.isEmpty() && !station.isValid()) {
            m_favourites->openFolder(id);
        }
    });
    sheet->open(sheetHost());
    name->lineEdit()->setFocus(Qt::OtherFocusReason);
}

void MainWindow::askRenameFolder(const QString& folderId)
{
    QString was;
    const QList<model::Folder> folders = m_library.folders();
    for (const model::Folder& f : folders) {
        if (f.id == folderId) {
            was = f.name;
        }
    }
    if (was.isEmpty()) {
        return;
    }
    auto* sheet = new Sheet(tr("Rename folder"), this);
    auto* field = new QLineEdit(was, sheet);
    auto* name = new Field(tr("Name"), field, sheet);
    sheet->body()->addWidget(name);
    const FootButtons foot = sheet->setFoot(tr("Rename"));
    const auto fit = [sheet, primary = foot.primary](const QString& text) {
        const bool named = !text.trimmed().isEmpty();
        primary->setEnabled(named);
        sheet->setFootLine(State::Note, named ? QString() : tr("Type a name first."));
    };
    fit(was);
    connect(field, &QLineEdit::textChanged, foot.primary, fit);
    connect(foot.primary, &QPushButton::clicked, sheet, [this, sheet, field, folderId] {
        m_library.renameFolder(folderId, field->text().trimmed());
        sheet->finish(true);
        // The folder's name is made anew: the keyboard goes back to it.
        QTimer::singleShot(0, m_favourites, &FavouritesPage::takeKeyboardAtFolders);
    });
    sheet->open(sheetHost());
    field->selectAll();
    field->setFocus(Qt::OtherFocusReason);
}

void MainWindow::askDeleteFolder(const QString& folderId)
{
    model::Folder folder;
    const QList<model::Folder> folders = m_library.folders();
    for (const model::Folder& f : folders) {
        if (f.id == folderId) {
            folder = f;
        }
    }
    if (folder.id.isEmpty()) {
        return;
    }
    //: What deleting a folder does: the library keeps its stations, in no folder.
    const QString detail = folder.count == 0
                               ? tr("It holds no station.")
                               : tr("Its %Ln station(s) stay in Favourites, in no folder.", nullptr, folder.count);
    confirmDestructive(sheetHost(), tr("Delete the folder %1?").arg(folder.name), detail, tr("Delete folder"),
                       [this, folder] {
                           if (!m_library.removeFolder(folder.id)) {
                               return;
                           }
                           toast(folder.count == 0
                                     ? tr("Deleted the folder %1.").arg(folder.name)
                                     : tr("Deleted the folder %1. Its station(s) stay in Favourites.", nullptr,
                                          folder.count)
                                           .arg(folder.name),
                                 tr("Undo"), [this] {
                                     m_library.undoRemoveFolder();
                                     QTimer::singleShot(0, m_favourites, &FavouritesPage::takeKeyboardAtFolders);
                                 });
                           QTimer::singleShot(0, m_favourites, &FavouritesPage::takeKeyboardAtFolders);
                       });
}

void MainWindow::search(const QString& text)
{
    // Search reads words, runs of letters and digits: "-" or "*" alone would find every station.
    if (std::none_of(text.cbegin(), text.cend(), [](QChar c) { return c.isLetterOrNumber(); })) {
        // The field was emptied: back to where the search started.
        if (currentPlace() == Results && m_results->query().text.trimmed().size() > 0) {
            m_results->setText(text);
            goBack();
        }
        return;
    }
    if (currentPlace() == Results) {
        m_results->setText(text);
        return;
    }
    model::SearchQuery query;
    query.text = text;
    m_results->setQuery(query);
    openPlace(Results);
}

void MainWindow::openResults(const model::SearchQuery& query)
{
    m_top->clearSearchQuietly();
    m_results->setQuery(query);
    openPlace(Results);
}

void MainWindow::buildShortcuts()
{
    // The keys of the shortcut table are set by the desk; the mouse's Back button is not a key.
    auto* back = new QShortcut(QKeySequence(Qt::Key_Back), this);
    connect(back, &QShortcut::activated, this, [this] { goBack(); });
}

void MainWindow::showState()
{
    const model::PlayingState state = m_player.state();
    m_bar->setState(state, state.hasStation() && m_library.isFavourite(state.station.id));
    const model::Stations favourites = m_library.favourites();
    // As the player steps: from the station in the bar, playing or not.
    const QString& at = state.station.id;
    m_bar->setFavouriteSteps(static_cast<int>(favourites.size()), model::favouriteStepName(favourites, at, -1),
                             model::favouriteStepName(favourites, at, 1));
    const QString playing = state.isActive() ? state.station.id : QString();
    // The taskbar shows the title: what plays, then the app; the app alone when nothing plays.
    if (state.isActive() && state.station.isValid()) {
        const QString what = state.song.isEmpty() ? state.station.name
                                                  : tr("%1 \u00B7 %2").arg(state.song.line(), state.station.name);
        setWindowTitle(what + u" - Radiobox"_s);
    } else {
        setWindowTitle(u"Radiobox"_s);
    }
    m_home->setPlaying(playing);
    m_browse->setPlaying(playing);
    m_favourites->setPlaying(playing);
    m_results->setPlaying(playing);
}

Page* MainWindow::page(int place) const
{
    return qobject_cast<Page*>(m_pages->widget(place));
}

int MainWindow::currentPlace() const
{
    return m_pages->currentIndex();
}

void MainWindow::takeKeyboard()
{
    const QWidget* had = focusWidget();
    if ((had == nullptr || !had->isVisible()) && m_pages->currentWidget() != nullptr) {
        m_pages->currentWidget()->setFocus(Qt::ActiveWindowFocusReason);
    }
}

void MainWindow::openPlace(int place)
{
    if (place < 0 || place >= m_pages->count()) {
        return;
    }
    // The rail stays usable beside a sheet: going to a place closes it as a click beside it does.
    for (Sheet* sheet : m_ground->findChildren<Sheet*>()) {
        if (sheet->isOpen()) {
            sheet->requestClose();
            if (sheet->isOpen()) {
                return;
            }
        }
    }
    const int from = currentPlace();
    // History narrowed to one station from Now playing shows every station's songs once left.
    if (from == History && place != History && m_history->station().isValid()) {
        m_history->showStation({});
    }
    if (from != place) {
        m_trail << from;
        if (m_trail.size() > kTrailLength) {
            m_trail.removeFirst();
        }
    }
    // Focus in the page going away stays on the pages, not on the next page's first control...
    const bool inPages = m_pages->isAncestorOf(QApplication::focusWidget());
    if (inPages) {
        m_pages->setFocus(Qt::OtherFocusReason);
    }
    // Now playing rises from the playing bar and sinks back to it; other places fade.
    const PageMotion::Kind motion = place == NowPlaying ? PageMotion::Kind::Rise
                                    : from == NowPlaying ? PageMotion::Kind::Sink
                                                         : PageMotion::Kind::Fade;
    QPixmap before;
    if (from != place && m_pages->isVisible() && PageMotion::wanted(motion)) {
        before = PageMotion::picture(m_pages);
    }
    m_pages->setCurrentIndex(place);
    PageMotion::play(m_pages, before, motion);
    // The page that comes is raised in the stack; a toast still showing stays above it, or its
    // Undo would be drawn but not reached by the pointer.
    const auto toasts = m_pages->findChildren<QWidget*>(u"toastHost"_s, Qt::FindDirectChildrenOnly);
    for (QWidget* host : toasts) {
        host->raise();
    }
    // ...and then goes to the page that came, by its name, as a browser does with a new page:
    // a screen reader says where the user is, and Tab goes on from its top.
    if (inPages || QApplication::focusWidget() == m_pages) {
        m_pages->currentWidget()->setFocus(Qt::OtherFocusReason);
    }
    if (place == NowPlaying) {
        // Now playing is no place of the rail: none is marked while it is open.
        if (QButtonGroup* group = m_places.constFirst()->group()) {
            group->setExclusive(false);
            for (QAbstractButton* b : std::as_const(m_places)) {
                b->setChecked(false);
            }
            group->setExclusive(true);
        }
    } else {
        m_rail->setCurrent(place == Results ? Browse : place);
    }
    // Back leads to where a search, or Now playing's Show all, came from.
    const bool fromShowAll = place == History && from == NowPlaying && m_history->station().isValid();
    if (place != from) {
        m_top->setBackShown(place == Results || fromShowAll);
    }
    if (place != Results && !m_top->search()->text().isEmpty()) {
        m_top->clearSearchQuietly();
    }
    m_bar->setNowPlayingOpen(place == NowPlaying);
    m_screens->setNowPlayingOpen(place == NowPlaying);
}

bool MainWindow::goBack()
{
    if (m_trail.isEmpty()) {
        return false;
    }
    const int to = m_trail.takeLast();
    const int size = static_cast<int>(m_trail.size());
    openPlace(to);
    // Going back is no step forward: the trail loses the place just left.
    m_trail.resize(size);
    return true;
}

void MainWindow::toggleNowPlaying()
{
    if (currentPlace() == NowPlaying) {
        goBack();
    } else {
        openPlace(NowPlaying);
    }
}

void MainWindow::openSettings(int page)
{
    m_desk->openSettings(page);
}

QMenu* MainWindow::openMainMenu()
{
    QMenu* menu = mainMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    connect(menuAction(menu, u"settings"_s), &QAction::triggered, this, &MainWindow::openSettings);
    connect(menuAction(menu, u"addStation"_s), &QAction::triggered, this, &MainWindow::openAddStation);
    connect(menuAction(menu, u"import"_s), &QAction::triggered, this, &MainWindow::openImport);
    connect(menuAction(menu, u"export"_s), &QAction::triggered, this, &MainWindow::openExport);
    m_screens->dressMainMenu(menu);
    m_desk->dressMainMenu(menu);
    // The button stays pressed while its menu is open.
    QToolButton* button = m_top->menuButton();
    button->setDown(true);
    connect(menu, &QMenu::aboutToHide, button, [button] { button->setDown(false); });
    popUnder(menu, button);
    return menu;
}

QMenu* MainWindow::buildStationMenu(const model::Station& station, bool inFavourites)
{
    const bool favourite = m_library.isFavourite(station.id);
    const model::PlayingState now = m_player.state();
    const bool here = now.station.id == station.id;
    const bool playing = here && (now.phase == model::PlayingState::Phase::Playing
                                  || now.phase == model::PlayingState::Phase::Reconnecting);
    QMenu* menu = stationMenu(station, favourite, this,
                              StationMenuPlace{.inFavourites = inFavourites, .playing = playing,
                                               .recording = here && now.recording});
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (QAction* record = menuAction(menu, u"record"_s)) {
        connect(record, &QAction::triggered, this, [this, start = !now.recording] { m_player.setRecording(start); });
    }
    connect(menuAction(menu, u"play"_s), &QAction::triggered, this, [this, station] { m_player.play(station); });
    connect(menuAction(menu, u"favourite"_s), &QAction::triggered, this,
            [this, station, favourite] { changeFavourite(station, !favourite); });
    // Queued: the station menu is still closing when its item fires, and a menu opened then
    // closes with it.
    connect(
        menuAction(menu, u"folder"_s), &QAction::triggered, this,
        [this, station, inFavourites] { openFolderMenu(station, inFavourites); }, Qt::QueuedConnection);
    connect(menuAction(menu, u"edit"_s), &QAction::triggered, this, [this, station] { openEditStation(station); });
    connect(menuAction(menu, u"copyAddress"_s), &QAction::triggered, this,
            [this, station] {
                QGuiApplication::clipboard()->setText(station.address);
                toast(tr("Copied the address of %1.").arg(station.name));
            });
    menuAction(menu, u"copyAddress"_s)->setEnabled(!station.address.isEmpty());
    const QUrl site(station.homepage);
    const bool web = site.isValid() && (site.scheme() == u"https" || site.scheme() == u"http");
    menuAction(menu, u"website"_s)->setEnabled(web);
    connect(menuAction(menu, u"website"_s), &QAction::triggered, this, [site] { QDesktopServices::openUrl(site); });
    connect(menuAction(menu, u"vote"_s), &QAction::triggered, this, [this, station] { m_catalogue.vote(station); });
    if (QAction* wake = menuAction(menu, u"wake"_s)) {
        connect(wake, &QAction::triggered, this, [this, station] { m_screens->openAlarm(station); });
    }
    if (QAction* hide = menuAction(menu, u"hide"_s)) {
        connect(hide, &QAction::triggered, this, [this, station] {
            m_catalogue.hide(station);
            // The station leaves every list at once: say so, with the way back.
            model::Options* options = m_desk != nullptr ? m_desk->options() : nullptr;
            const QString text = tr("Hid %1 from Home, Browse and search.").arg(station.name);
            if (options == nullptr) {
                toast(text);
                return;
            }
            toast(text, tr("Undo"), [options, id = station.id] { options->showStation(id); });
        });
    }
    if (inFavourites) {
        const QString folder = m_favourites->folder();
        const model::Stations shown = m_library.favouritesIn(folder);
        int at = -1;
        for (int i = 0; i < shown.size(); ++i) {
            if (shown.at(i).id == station.id) {
                at = i;
            }
        }
        // Pinned ones stay first: an unpinned one does not go above them, nor a pinned one below.
        const bool upOk = at > 0 && shown.at(at - 1).pinned == station.pinned;
        const bool downOk = at >= 0 && at + 1 < shown.size() && shown.at(at + 1).pinned == station.pinned;
        menuAction(menu, u"moveUp"_s)->setEnabled(upOk);
        menuAction(menu, u"moveDown"_s)->setEnabled(downOk);
        connect(menuAction(menu, u"moveUp"_s), &QAction::triggered, this,
                [this, station, at, folder] { m_library.moveFavourite(station, at - 1, folder); });
        connect(menuAction(menu, u"moveDown"_s), &QAction::triggered, this,
                [this, station, at, folder] { m_library.moveFavourite(station, at + 1, folder); });
        connect(menuAction(menu, u"pin"_s), &QAction::triggered, this,
                [this, station] { m_library.setPinned(station, !station.pinned); });
    }
    return menu;
}

namespace {

void popMenu(QMenu* menu, QWidget* anchor, const QPoint& globalPos)
{
    if (anchor != nullptr) {
        // The button that opened the menu stays pressed while it is open.
        if (auto* button = qobject_cast<QAbstractButton*>(anchor)) {
            button->setDown(true);
            QObject::connect(menu, &QMenu::aboutToHide, button, [button] { button->setDown(false); });
        }
        popUnder(menu, anchor);
    } else {
        menu->popup(globalPos);
    }
}

} // namespace

QMenu* MainWindow::openStationMenu(const model::Station& station, QWidget* anchor, const QPoint& globalPos)
{
    QMenu* menu = buildStationMenu(station, false);
    popMenu(menu, anchor, globalPos);
    m_menuAnchor = anchor;
    m_menuAt = globalPos;
    return menu;
}

QMenu* MainWindow::openFavouriteMenu(const model::Station& station, QWidget* anchor, const QPoint& globalPos)
{
    QMenu* menu = buildStationMenu(station, true);
    popMenu(menu, anchor, globalPos);
    m_menuAnchor = anchor;
    m_menuAt = globalPos;
    return menu;
}

void MainWindow::openFolderMenu(const model::Station& station, bool move)
{
    auto* menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->setObjectName(u"folderMenu"_s);
    addMenuHeading(menu, move ? tr("Move to") : tr("Add to"));
    const auto put = [this, station](const QString& folderId) {
        if (!m_library.isFavourite(station.id)) {
            m_library.setFavourite(station, true);
        }
        m_library.moveToFolder(station, folderId);
    };
    for (const model::Folder& f : m_library.folders()) {
        // A name's "&" is a letter, not a key to underline.
        connect(addMenuItem(menu, u"folder"_s, tk::ui::buttonText(f.name)), &QAction::triggered, this, [put, id = f.id] { put(id); });
    }
    if (move) {
        connect(addMenuItem(menu, u"x"_s, tr("No folder")), &QAction::triggered, this, [put] { put({}); });
    }
    menu->addSeparator();
    connect(addMenuItem(menu, u"folder-plus"_s, tr("New folder...")), &QAction::triggered, this,
            [this, station] { askNewFolder(station); });
    // Where the station's menu stood: the pointer may be anywhere when it was opened by the keys.
    popMenu(menu, m_menuAnchor, m_menuAt);
}

namespace {

/// A toast's buttons are reached by Tab and F6, not by a press: pressed with the mouse they took
/// the keyboard, and the toast, going with it, handed it back as a shortcut does, lighting a
/// focus ring on the card acted on.
Toast* pressedWithoutFocus(Toast* toast)
{
    if (toast->actionButton() != nullptr) {
        toast->actionButton()->setFocusPolicy(Qt::TabFocus);
    }
    toast->dismissButton()->setFocusPolicy(Qt::TabFocus);
    return toast;
}

} // namespace

Toast* MainWindow::toast(const QString& text, const QString& action, std::function<void()> onAction)
{
    return pressedWithoutFocus(showToast(m_pages, text, action, std::move(onAction)));
}

void MainWindow::showProblem(const QString& text, const QString& action, std::function<void()> onAction)
{
    Toast* shown = pressedWithoutFocus(showToast(m_pages, text, action, std::move(onAction), tk::ui::State::Error));
    // Read at the listener's pace: it stays until put away, not the usual few seconds. One held
    // while a sheet is open gets its place when the sheet closes.
    shown->installEventFilter(new ToastStays(shown));
    ToastStays::stop(shown);
}

void MainWindow::sayRecordingSaved(const QString& station, int files, int wholeSeconds)
{
    QString text;
    if (wholeSeconds > 0) {
        const QString length = wholeSeconds >= 60 ? tr("%n minute(s)", nullptr, wholeSeconds / 60)
                                                  : tr("%n second(s)", nullptr, wholeSeconds);
        text = tr("Recording of %1 stopped: saved as one file, %2 long.").arg(station, length);
    } else {
        text = tr("Recording of %1 stopped: %Ln song(s) saved.", nullptr, files).arg(station);
    }
    toast(text, tr("Open Recordings"), [this] { openPlace(Recordings); });
}

void MainWindow::changeFavourite(const model::Station& station, bool favourite)
{
    m_library.setFavourite(station, favourite);
    if (!favourite) {
        toast(tr("Removed %1 from Favourites.").arg(station.name), tr("Undo"),
              [this, station] { m_library.undoRemove(station); });
    }
}

void MainWindow::keyPressEvent(QKeyEvent* event)
{
    // Play or stop (Space) wherever the focus is not a control that takes it (a field, a button).
    if (shortcuts::keysOf(shortcuts::Command::PlayOrStop).contains(QKeySequence(event->keyCombination()))) {
        m_player.playOrStop();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

bool MainWindow::focusNextPrevChild(bool next)
{
    QWidget* from = QApplication::focusWidget();
    // An open sheet keeps Tab to itself.
    for (QWidget* up = from; up != nullptr && up != this; up = up->parentWidget()) {
        if (qobject_cast<tk::ui::Sheet*>(up) != nullptr) {
            return QWidget::focusNextPrevChild(next);
        }
    }
    QWidget* to = nextInReadingOrder({m_rail, m_ground, m_bar}, from, next);
    if (to == nullptr) {
        return QWidget::focusNextPrevChild(next);
    }
    to->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
    for (QWidget* up = to->parentWidget(); up != nullptr && up != this; up = up->parentWidget()) {
        if (auto* area = qobject_cast<QScrollArea*>(up)) {
            area->ensureWidgetVisible(to);
        }
    }
    return true;
}

void MainWindow::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    // The keyboard starts on the place shown, as when a place opens, not on the first button
    // Qt finds (the playing bar's heart): Tab goes on from the page's top, and a button hidden
    // later (the heart when a station fails) does not hand its focus on with a ring.
    if (focusWidget() == nullptr && m_pages->currentWidget() != nullptr) {
        m_pages->currentWidget()->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    fitWidth();
}

void MainWindow::fitWidth()
{
    const bool narrow = width() / textScale() < kNarrowBelow;
    if (narrow == m_narrow && m_fitted) {
        return;
    }
    m_fitted = true;
    m_narrow = narrow;
    m_top->setNarrow(narrow);
    m_bar->setNarrow(narrow);
    for (int i = 0; i < m_pages->count(); ++i) {
        if (Page* p = page(i)) {
            p->setNarrow(narrow);
        }
    }
}

} // namespace radiobox::ui
