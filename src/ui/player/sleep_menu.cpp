#include "ui/player/sleep_menu.h"

#include "tk/ui/fields.h"
#include "tk/ui/style.h"
#include "tk/ui/text.h"
#include "ui/model/player_tools.h"
#include "ui/player/player_parts.h"
#include "ui/player/player_text.h"

#include <QAction>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QMenu>
#include <QPushButton>
#include <QSpinBox>

using namespace Qt::StringLiterals;
using namespace tk::ui;

namespace radiobird::ui::player {

namespace {

constexpr int kMenuWidth = 230;
constexpr int kSheetWidth = 400;
constexpr int kFieldWidth = 120;
constexpr int kMostMinutes = 1440;

QString tr(const char* text)
{
    return QCoreApplication::translate("radiobird::ui::player", text);
}

} // namespace

QMenu* sleepMenu(model::PlayerTools& tools, QWidget* parent, std::function<void()> another)
{
    auto* menu = new QMenu(parent);
    menu->setObjectName(u"sleepMenu"_s);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    setMenuBoxWidth(menu, kMenuWidth);
    const bool on = tools.sleepSecondsLeft() >= 0;
    addMenuHeading(menu, tr("Stop playing after"));
    for (const int minutes : kSleepChoices) {
        QAction* item = menu->addAction(minutesText(minutes));
        item->setObjectName(u"sleep%1"_s.arg(minutes));
        item->setCheckable(true);
        item->setChecked(on && tools.sleepMinutes() == minutes);
        QObject::connect(item, &QAction::triggered, menu, [&tools, minutes] { tools.startSleep(minutes); });
    }
    QAction* other = menu->addAction(tr("Another time..."));
    other->setObjectName(u"sleepOther"_s);
    QObject::connect(other, &QAction::triggered, menu, [another = std::move(another)] { another(); });
    if (on) {
        menu->addSeparator();
        QAction* off = addMenuItem(menu, u"x"_s, tr("Turn the timer off"));
        off->setObjectName(u"sleepOff"_s);
        QObject::connect(off, &QAction::triggered, menu, [&tools] { tools.stopSleep(); });
    }
    addMenuNote(menu, tr("The sound fades out over the last minute."));
    return menu;
}

SleepTimeSheet::SleepTimeSheet(model::PlayerTools& tools, QWidget* parent)
    : Sheet(tr("Sleep timer"), parent)
    , m_tools(tools)
    , m_minutes(new QSpinBox(this))
{
    setObjectName(u"sleepTimeSheet"_s);
    setWidthPx(kSheetWidth);
    m_minutes->setRange(1, kMostMinutes);
    m_minutes->setValue(tools.sleepMinutes());
    m_minutes->setFixedWidth(scaled(kFieldWidth));
    auto* field = new Field(tr("Stop playing after this many minutes"), m_minutes, this);
    body()->addWidget(field);
    body()->addWidget(new StatusLine(State::Note, tr("The sound fades out over the last minute."), {}, this));
    const FootButtons foot = setFoot(tr("Start the timer"));
    connect(foot.primary, &QPushButton::clicked, this, [this] {
        m_tools.startSleep(m_minutes->value());
        finish(true);
    });
}

SleepTimeSheet::~SleepTimeSheet() = default;

} // namespace radiobird::ui::player
