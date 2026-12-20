#include "ui/shell/tray.h"

#include "tk/ui/buttons.h"
#include "tk/ui/icons.h"
#include "tk/ui/overlays.h"
#include "tk/ui/text.h"
#include "ui/model/player_tools.h"
#include "ui/model/sources.h"
#include "ui/parts/text_lines.h"
#include "ui/player/player_text.h"
#include "ui/player/sleep_menu.h"

#include <QAction>
#include <QLabel>
#include <QMenu>
#include <QSystemTrayIcon>
#include <QWidgetAction>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobox::ui {

namespace {

constexpr int kPresets = 9;
constexpr int kMenuWidth = 330;

/// The panel draws the tray's menu itself from its actions (StatusNotifierItem's dbusmenu), not
/// from the widgets: a heading or a note drawn by a widget reaches it as an empty line unless the
/// action carries the words too.
void nameWidgetLines(QMenu* menu)
{
    for (QAction* action : menu->actions()) {
        auto* line = qobject_cast<QWidgetAction*>(action);
        if (line == nullptr || !line->text().isEmpty() || line->defaultWidget() == nullptr) {
            continue;
        }
        auto* words = qobject_cast<QLabel*>(line->defaultWidget());
        if (words == nullptr) {
            words = line->defaultWidget()->findChild<QLabel*>();
        }
        if (words != nullptr) {
            line->setText(words->text());
        }
    }
}

} // namespace

Tray::Tray(model::Player& player, model::Library& library, model::PlayerTools* tools, QObject* parent)
    : QObject(parent)
    , m_player(player)
    , m_library(library)
    , m_tools(tools)
    , m_icon(new QSystemTrayIcon(icons::themed(u"radio"_s, Tone::Accent), this))
    , m_menu(new QMenu)
{
    m_menu->setObjectName(u"trayMenu"_s);
    m_menu->setMinimumWidth(scaled(kMenuWidth));
    m_icon->setContextMenu(m_menu);
    connect(m_menu, &QMenu::aboutToShow, this, &Tray::fill);
    connect(m_icon, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
            Q_EMIT activated();
        } else if (reason == QSystemTrayIcon::MiddleClick && m_player.state().hasStation()) {
            // As a media player's icon does: the middle button plays or stops.
            m_player.playOrStop();
        }
    });
    // The desktop keeps the picture it was handed: another accent colour or theme hands a new
    // one at once, not at the next change of the tooltip.
    connect(tk::ui::notifier(), &tk::ui::StyleNotifier::changed, this,
            [this] { m_icon->setIcon(icons::themed(u"radio"_s, Tone::Accent)); });
    connect(&m_player, &model::Player::stateChanged, this, &Tray::showState);
    showState();
    fill();
}

Tray::~Tray()
{
    delete m_menu;
}

bool Tray::desktopHasTray()
{
    return QSystemTrayIcon::isSystemTrayAvailable();
}

void Tray::setShown(bool shown)
{
    m_icon->setVisible(shown);
}

bool Tray::isShown() const
{
    return m_icon->isVisible();
}

QMenu* Tray::menu()
{
    return m_menu;
}

void Tray::showMessage(const QString& title, const QString& text)
{
    m_icon->showMessage(title, text, icons::themed(u"radio"_s, Tone::Accent));
}

void Tray::showState()
{
    const model::PlayingState state = m_player.state();
    m_icon->setToolTip(state.hasStation() ? tk::ui::plainTip(tr("Radiobox: %1").arg(state.station.name)) : u"Radiobox"_s);
}

void Tray::fill()
{
    m_menu->clear();
    // The sleep timer's menu is made anew each time; the last one goes with the old lines.
    delete m_sleep;
    const model::PlayingState state = m_player.state();
    // A long name or song title is cut, so the menu keeps its width.
    const int words = scaled(kMenuWidth) - (2 * pad::row()) - gap::small();
    if (state.hasStation()) {
        addMenuHeading(m_menu,
                       cut(state.song.isEmpty() ? state.station.name
                                                : tr("%1 · %2").arg(isolated(state.station.name), state.song.line()),
                           tk::ui::font(Role::Label), words));
    }
    const bool active = state.isActive();
    QAction* play = addMenuItem(m_menu, active ? u"square"_s : u"play"_s, active ? tr("Stop") : tr("Play"));
    play->setObjectName(u"playOrStop"_s);
    play->setEnabled(state.hasStation());
    connect(play, &QAction::triggered, &m_player, &model::Player::playOrStop);
    QAction* next = addMenuItem(m_menu, u"skip-forward"_s, tr("Next favourite"));
    next->setObjectName(u"nextFavourite"_s);
    next->setEnabled(!m_library.favourites().isEmpty());
    connect(next, &QAction::triggered, &m_player, &model::Player::playNextFavourite);
    QAction* record = addMenuItem(m_menu, state.recording ? u"circle-stop"_s : u"circle-dot"_s,
                                  state.recording ? tr("Stop recording · %1").arg(player::clockText(state.recordedSeconds))
                                                  : tr("Record"));
    record->setObjectName(u"record"_s);
    record->setEnabled(active || state.recording);
    connect(record, &QAction::triggered, this,
            [this, on = !state.recording] { m_player.setRecording(on); });

    const model::Stations favourites = m_library.favourites().mid(0, kPresets);
    if (!favourites.isEmpty()) {
        m_menu->addSeparator();
        addMenuHeading(m_menu, tr("Favourites"));
        for (const model::Station& station : favourites) {
            const bool playing = active && station.id == state.station.id;
            QAction* item =
                m_menu->addAction(tk::ui::buttonText(cut(station.name, m_menu->font(), words - size::icon() - gap::items())));
            if (playing) {
                item->setIcon(icons::themed(u"check"_s, Tone::Accent));
            }
            item->setObjectName(u"preset"_s);
            if (playing) {
                QFont bold = item->font();
                bold.setBold(true);
                item->setFont(bold);
            }
            connect(item, &QAction::triggered, this, [this, station] { m_player.play(station); });
        }
    }

    m_menu->addSeparator();
    if (m_tools != nullptr) {
        QMenu* sleep = player::sleepMenu(*m_tools, m_menu, [this] { Q_EMIT sleepTimeRequested(); });
        sleep->setTitle(tr("Sleep timer"));
        sleep->setIcon(icons::themed(u"timer"_s));
        sleep->menuAction()->setObjectName(u"sleepTimer"_s);
        m_menu->addMenu(sleep);
        nameWidgetLines(sleep);
        m_sleep = sleep;
    }
    QAction* open = addMenuItem(m_menu, u"app-window"_s, tr("Open Radiobox"));
    open->setObjectName(u"open"_s);
    connect(open, &QAction::triggered, this, &Tray::openRequested);
    QAction* quit = addMenuItem(m_menu, u"power"_s, tr("Quit"), QKeySequence(Qt::CTRL | Qt::Key_Q));
    quit->setObjectName(u"quit"_s);
    connect(quit, &QAction::triggered, this, &Tray::quitRequested);
    nameWidgetLines(m_menu);
}

} // namespace radiobox::ui
