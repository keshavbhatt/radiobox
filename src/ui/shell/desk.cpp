#include "ui/shell/desk.h"

#include "tk/ui/buttons.h"
#include "tk/ui/overlays.h"
#include "tk/ui/shared.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "ui/model/options.h"
#include "ui/model/player_tools.h"
#include "ui/model/sources.h"
#include "ui/pages/history_page.h"
#include "ui/parts/menus.h"
#include "ui/player/equalizer_panel.h"
#include "ui/player/player_screens.h"
#include "ui/player/player_text.h"
#include "ui/player/small_player.h"
#include "ui/sheets/settings_sheet.h"
#include "ui/shell/info_sheets.h"
#include "ui/shell/main_window.h"
#include "ui/shell/playing_bar.h"
#include "ui/shell/top_bar.h"
#include "ui/shell/tray.h"
#include "ui/shell/welcome.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QFileInfo>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QShortcut>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui {

namespace {

constexpr int kVolumeStep = 5;
constexpr int kMostVolume = 100;
constexpr int kNoteWidth = 440;
constexpr int kShortcutsWidth = 520;
constexpr int kShortcutsHeight = 560;

QString keyName(const QKeySequence& key)
{
    return key.toString(QKeySequence::PortableText);
}

} // namespace

Desk::Desk(MainWindow& window, const Sources& sources)
    : QObject(&window)
    , m_window(window)
    , m_catalogue(sources.catalogue)
    , m_library(sources.library)
    , m_player(sources.player)
    , m_recordings(sources.recordings)
    , m_options(sources.options)
{
    installKeys();
    m_window.installEventFilter(this);
    if (sources.tools != nullptr) {
        // With the window closed or away, the alarm's words come as a desktop notice.
        connect(sources.tools, &model::PlayerTools::alarmRang, this,
                [this](const QTime& time, const QString& station, bool rampUp) {
                    if (!m_window.isVisible() || m_window.isMinimized()) {
                        notify(tr("Alarm"), player::alarmRangText(time, station, rampUp), false);
                    }
                });
    }
    setTrayAvailable(Tray::desktopHasTray());
    watchNotices();
    if (m_options != nullptr) {
        connect(m_options, &model::Options::problem, &m_window, [this](const QString& text) { m_window.showProblem(text); });
        connect(m_options, &model::Options::stationListUpdated, &m_window, [this](int stations) {
            m_window.toast(tr("Updated the station list: %Ln station(s).", nullptr, stations));
        });
    }
}

Desk::~Desk() = default;

void Desk::setHooks(Hooks hooks)
{
    m_hooks = std::move(hooks);
}

void Desk::installKeys()
{
    const QList<shortcuts::Binding> all = shortcuts::bindings();
    QStringList taken;
    for (const shortcuts::Binding& b : all) {
        taken << keyName(b.key);
    }
    // The buttons that carried a key of the table give it up: one key, one owner. The table's
    // key clicks the button while it shows, so it does what the button does.
    for (QAbstractButton* button : m_window.findChildren<QAbstractButton*>()) {
        const QString key = keyName(button->shortcut());
        if (!key.isEmpty() && taken.contains(key)) {
            m_owners.insert(key, button);
            button->setShortcut({});
        }
    }
    for (QShortcut* other : m_window.findChildren<QShortcut*>()) {
        if (taken.contains(keyName(other->key()))) {
            other->setEnabled(false);
        }
    }
    for (const shortcuts::Binding& b : all) {
        // Space is the window's own: a button with the focus takes it first.
        if (b.command == shortcuts::Command::PlayOrStop) {
            continue;
        }
        auto* key = new QShortcut(b.key, &m_window);
        key->setObjectName(u"key:"_s + keyName(b.key));
        connect(key, &QShortcut::activated, this, [this, b] {
            QAbstractButton* owner = m_owners.value(keyName(b.key));
            if (owner != nullptr && owner->isVisible() && owner->isEnabled()) {
                owner->click();
            } else {
                run(b.command, b.index);
            }
        });
        m_keys << key;
    }
}

void Desk::run(shortcuts::Command command, int index)
{
    using shortcuts::Command;
    const model::PlayingState state = m_player.state();
    player::PlayerScreens* screens = m_window.playerScreens();
    switch (command) {
    case Command::PlayOrStop:
        m_player.playOrStop();
        break;
    case Command::NextFavourite:
    case Command::PreviousFavourite:
        // The keys do what the grey buttons would not: they say why, not nothing.
        if (m_library.favouriteCount({}) == 0) {
            m_window.toast(tr("Keep stations with their heart to step through them."));
        } else if (command == Command::NextFavourite) {
            m_player.playNextFavourite();
        } else {
            m_player.playPreviousFavourite();
        }
        break;
    case Command::Preset:
        if (const model::Stations favourites = m_library.favourites(); index >= 0 && index < favourites.size()) {
            m_player.play(favourites.at(index));
        } else if (favourites.isEmpty()) {
            m_window.toast(tr("Keep stations with their heart to step through them."));
        } else {
            m_window.toast(tr("There is no favourite number %1: Ctrl+1 to Ctrl+%Ln play the ones kept.", nullptr,
                              static_cast<int>(favourites.size()))
                               .arg(index + 1));
        }
        break;
    case Command::Louder:
        m_player.setVolume(std::min(kMostVolume, state.volume + kVolumeStep));
        break;
    case Command::Quieter:
        m_player.setVolume(std::max(0, state.volume - kVolumeStep));
        break;
    case Command::Mute:
        m_player.setMuted(!state.muted);
        break;
    case Command::Record:
        if (state.recording || state.phase == model::PlayingState::Phase::Playing ||
            state.phase == model::PlayingState::Phase::Reconnecting) {
            m_player.setRecording(!state.recording);
        } else {
            // The key does what the grey button would not: it says why, not nothing.
            m_window.toast(state.phase == model::PlayingState::Phase::Connecting
                               ? tr("Recording can start once the station plays.")
                               : tr("Play a station to record it."));
        }
        break;
    case Command::Equalizer:
        if (screens != nullptr) {
            if (screens->equalizer() != nullptr) {
                screens->equalizer()->close();
            } else {
                screens->openEqualizer();
            }
        }
        break;
    case Command::NowPlaying:
        m_window.toggleNowPlaying();
        break;
    case Command::FullVisualizer:
        if (screens != nullptr) {
            if (screens->isFullScreen()) {
                screens->closeFullScreen();
            } else {
                screens->openFullScreen();
            }
        }
        break;
    case Command::SmallPlayer:
        if (screens != nullptr) {
            screens->openSmallPlayer();
        }
        break;
    case Command::Search:
        m_window.topBar()->search()->setFocus(Qt::ShortcutFocusReason);
        m_window.topBar()->search()->selectAll();
        break;
    case Command::AddToFavourites:
        if (state.hasStation()) {
            m_window.changeFavourite(state.station, !m_library.isFavourite(state.station.id));
        } else {
            m_window.toast(tr("Play a station to keep it in Favourites."));
        }
        break;
    case Command::AddStation:
        m_window.openAddStation();
        break;
    case Command::Edit:
        if (state.hasStation()) {
            m_window.openEditStation(state.station);
        } else {
            m_window.toast(tr("Play a station to edit it."));
        }
        break;
    case Command::SearchHistory: {
        m_window.openPlace(MainWindow::History);
        QAbstractButton* search = m_owners.value(keyName(QKeySequence(Qt::CTRL | Qt::Key_F)));
        if (search != nullptr && search->isVisible()) {
            search->click();
        } else {
            m_window.historyPage()->searchBox()->setFocus(Qt::ShortcutFocusReason);
        }
        break;
    }
    case Command::Back:
        m_window.goBack();
        break;
    case Command::MainMenu:
        m_window.openMainMenu();
        break;
    case Command::Settings:
        openSettings();
        break;
    case Command::Shortcuts:
        openShortcuts();
        break;
    case Command::Quit:
        quit();
        break;
    }
}

SettingsSheet* Desk::openSettings(int page)
{
    SettingsSheet* sheet = settingsSheet(&m_window, SettingsContext{.options = m_options,
                                                                     .catalogue = &m_catalogue,
                                                                     .trayAvailable = m_trayAvailable});
    sheet->setCurrentPage(page);
    sheet->setAttribute(Qt::WA_DeleteOnClose);
    sheet->open(m_window.sheetHost());
    // Typing finds a setting; the first page's first control is not taken by an arrow key.
    sheet->searchField()->setFocus(Qt::OtherFocusReason);
    return sheet;
}

ShortcutSheet* Desk::openShortcuts()
{
    auto* sheet = new ShortcutSheet(shortcuts::sheetGroups(), {}, &m_window);
    sheet->setObjectName(u"shortcutSheet"_s);
    // The mock's 520 by 560: the list scrolls.
    sheet->setWidthPx(kShortcutsWidth);
    sheet->setMaximumHeight(scaled(kShortcutsHeight));
    shortcuts::showRanges(sheet);
    sheet->open(m_window.sheetHost());
    return sheet;
}

Sheet* Desk::openWhatsNew()
{
    WhatsNewSheet* sheet = info::whatsNewSheet(m_hooks.changelog, &m_window);
    if (sheet != nullptr) {
        sheet->open(m_window.sheetHost());
    }
    return sheet;
}

Sheet* Desk::openReport()
{
    ReportSheet* sheet = info::reportSheet(m_hooks.version, &m_window);
    sheet->open(m_window.sheetHost());
    return sheet;
}

Sheet* Desk::openMoreApps()
{
    MoreAppsSheet* sheet = info::moreAppsSheet(&m_window);
    sheet->open(m_window.sheetHost());
    return sheet;
}

Sheet* Desk::openAbout()
{
    AboutSheet* sheet = info::aboutSheet(m_hooks.version, &m_window);
    connect(sheet, &AboutSheet::whatsNewRequested, this, [this] { openWhatsNew(); });
    connect(sheet, &AboutSheet::reportRequested, this, [this] { openReport(); });
    connect(sheet, &AboutSheet::shortcutsRequested, this, [this] { openShortcuts(); });
    sheet->open(m_window.sheetHost());
    return sheet;
}

WelcomeSheet* Desk::openWelcome(bool force)
{
    if (m_options == nullptr || (!force && m_options->value(model::Option::WelcomeDone).toBool())) {
        return nullptr;
    }
    auto* sheet = new WelcomeSheet(*m_options, m_catalogue, m_library, &m_window);
    connect(sheet, &WelcomeSheet::importRequested, this,
            [this](const QString& path, const QString& app) { m_window.openImportRead(path, app); });
    sheet->open(m_window.sheetHost());
    return sheet;
}

void Desk::dressMainMenu(QMenu* menu)
{
    const auto on = [menu, this](const QString& name, auto slot) {
        if (QAction* item = menuAction(menu, name)) {
            connect(item, &QAction::triggered, this, slot);
        }
    };
    on(u"shortcuts"_s, [this] { openShortcuts(); });
    on(u"whatsNew"_s, [this] { openWhatsNew(); });
    on(u"report"_s, [this] { openReport(); });
    on(u"moreApps"_s, [this] { openMoreApps(); });
    on(u"about"_s, [this] { openAbout(); });
    on(u"quit"_s, [this] { quit(); });
    if (QAction* whatsNew = menuAction(menu, u"whatsNew"_s)) {
        whatsNew->setEnabled(!info::releasesOf(m_hooks.changelog).isEmpty());
    }
}

void Desk::setTrayAvailable(bool available)
{
    m_trayAvailable = available;
    if (!available) {
        delete m_tray;
        m_tray = nullptr;
        QApplication::setQuitOnLastWindowClosed(true);
        return;
    }
    if (m_tray == nullptr) {
        player::PlayerScreens* screens = m_window.playerScreens();
        m_tray = new Tray(m_player, m_library, screens != nullptr ? &screens->tools() : nullptr, this);
        connect(m_tray, &Tray::openRequested, this, &Desk::raiseWindow);
        connect(m_tray, &Tray::quitRequested, this, &Desk::quit);
        connect(m_tray, &Tray::sleepTimeRequested, this, [this] {
            raiseWindow();
            if (player::PlayerScreens* s = m_window.playerScreens()) {
                s->openSleepTime();
            }
        });
        connect(m_tray, &Tray::activated, this, [this] {
            if (m_window.isVisible() && m_window.isActiveWindow()) {
                hideToTray();
            } else {
                raiseWindow();
            }
        });
    }
    // Radiobox lives on in the tray: it quits when asked, not when its window goes.
    QApplication::setQuitOnLastWindowClosed(false);
    m_tray->setShown(true);
}

void Desk::raiseWindow()
{
    player::PlayerScreens* screens = m_window.playerScreens();
    if (screens != nullptr && screens->smallPlayer() != nullptr && screens->smallPlayer()->isVisible()) {
        screens->backToWindow();
    }
    if (m_window.isMinimized()) {
        m_window.showNormal();
    } else {
        m_window.show();
    }
    m_window.raise();
    m_window.activateWindow();
    m_window.takeKeyboard();
}

void Desk::quit()
{
    m_quitting = true;
    Q_EMIT quitRequested();
    QCoreApplication::quit();
}

bool Desk::startsInTray() const
{
    return m_trayAvailable && m_options != nullptr && m_options->value(model::Option::StartWithComputer).toBool() &&
           m_options->value(model::Option::StartInTray).toBool();
}

bool Desk::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == &m_window && event->type() == QEvent::Close && !m_quitting) {
        if (closeToTray()) {
            event->ignore();
            return true;
        }
        quit();
    }
    return QObject::eventFilter(watched, event);
}

bool Desk::closeToTray()
{
    if (!m_trayAvailable || m_options == nullptr || !m_options->value(model::Option::CloseToTray).toBool()) {
        return false;
    }
    if (const tk::ui::Sheet* open = m_closeNote.data(); open != nullptr && open->isVisible()) {
        return true;
    }
    if (m_options->value(model::Option::CloseNoteOff).toBool() || m_noteShownThisRun) {
        hideToTray();
        return true;
    }
    m_noteShownThisRun = true;
    // With nothing playing there is no station to play on: the note says only where Radiobox is.
    const bool playing = m_player.state().isActive();
    auto* note = new Sheet(playing ? tr("Radiobox keeps playing") : tr("Radiobox is in the tray"), &m_window);
    note->setObjectName(u"closeNote"_s);
    note->setWidthPx(kNoteWidth);
    auto* words = new Paragraph(playing ? tr("The window is closed, and the station plays on. Radiobox is in the "
                                             "tray, by the clock: click the radio to bring the window back or to stop.")
                                        : tr("The window is closed. Radiobox is in the tray, by the clock: click the "
                                             "radio to bring the window back."),
                                note);
    note->body()->addWidget(words);
    auto* again = new QCheckBox(tr("Do not tell me again"), note);
    again->setObjectName(u"noteOff"_s);
    note->body()->addWidget(again);
    note->setCloseFoot();
    QPushButton* quitInstead = button(tr("Quit instead"), Kind::Link);
    quitInstead->setObjectName(u"quitInstead"_s);
    note->addFootLead(quitInstead);
    connect(again, &QCheckBox::toggled, this,
            [this](bool off) { m_options->setValue(model::Option::CloseNoteOff, off); });
    connect(quitInstead, &QPushButton::clicked, this, [this, note] {
        m_quitting = true;
        note->finish(false);
        quit();
    });
    connect(note, &Sheet::closed, this, [this, note] {
        note->deleteLater();
        if (!m_quitting) {
            hideToTray();
        }
    });
    m_closeNote = note;
    note->open(m_window.sheetHost());
    return true;
}

void Desk::hideToTray()
{
    m_window.hide();
    Q_EMIT closedToTray();
}

void Desk::notify(const QString& title, const QString& text, bool song)
{
    Q_EMIT noticeShown(title, text);
    if (m_hooks.notify) {
        m_hooks.notify(title, text, song);
    } else if (m_tray != nullptr) {
        m_tray->showMessage(title, text);
    }
}

void Desk::watchNotices()
{
    connect(&m_player, &model::Player::stateChanged, this, [this] {
        const model::PlayingState state = m_player.state();
        const QString song = state.isActive() ? state.song.line() : QString();
        if (song == m_lastSong) {
            return;
        }
        m_lastSong = song;
        // A notice is for a listener who is not looking at the window.
        if (!song.isEmpty() && m_options != nullptr && m_options->value(model::Option::NotifySong).toBool() &&
            !(m_window.isVisible() && m_window.isActiveWindow())) {
            notify(state.station.name, song, true);
        }
    });
    if (m_recordings == nullptr) {
        return;
    }
    m_recordingCount = static_cast<int>(m_recordings->recordings().size());
    connect(m_recordings, &model::Recordings::changed, this, [this] {
        const QList<model::Recording> all = m_recordings->recordings();
        const int count = static_cast<int>(all.size());
        const bool added = count > m_recordingCount;
        m_recordingCount = count;
        if (added && m_options != nullptr && m_options->value(model::Option::NotifyRecording).toBool()) {
            notify(tr("Recording saved"), QFileInfo(all.constFirst().path).fileName(), false);
        }
    });
}

} // namespace radiobox::ui
