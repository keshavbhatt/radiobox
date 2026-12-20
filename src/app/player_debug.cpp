#include "app/player_debug.h"

#include "ui/model/fake_data.h"
#include "ui/model/fake_player_tools.h"
#include "ui/model/sources.h"
#include "ui/player/alarm_sheet.h"
#include "ui/player/full_visualizer.h"
#include "ui/player/now_playing_page.h"
#include "ui/player/player_screens.h"
#include "ui/player/small_player.h"
#include "ui/player/visualizer_view.h"
#include "ui/shell/main_window.h"

#include <QPushButton>
#include <QTimer>

#include <array>
#include <memory>

using namespace Qt::StringLiterals;

namespace radiobox::app {

namespace {

// As the mocks draw them: 24:10 left of a 30 minute timer, 04:12 recorded.
constexpr int kSleepLeft = (24 * 60) + 10;
constexpr int kSleepMinutes = 30;
/// Measurements play at this volume, to be heard hardly at all.
constexpr int kQuiet = 8;
/// The band the mock of a band moved by hand shows.
constexpr int kHandMoved = -5;

ui::model::AlarmState mockAlarm(ui::model::PlayerTools& tools)
{
    ui::model::AlarmState alarm = tools.alarm();
    alarm.enabled = true;
    alarm.time = QTime(6, 30);
    alarm.days = 0x1F;
    return alarm;
}

/// Every second, the frames the player sent and the paints of each view, on standard error.
void watchVisualizer(ui::player::PlayerScreens& screens)
{
    auto* timer = new QTimer(&screens);
    auto frames = std::make_shared<int>(0);
    QObject::connect(&screens.tools(), &ui::model::PlayerTools::levelsChanged, timer, [frames] { ++*frames; });
    auto last = std::make_shared<std::array<qint64, 4>>(std::array<qint64, 4>{});
    timer->setTimerType(Qt::PreciseTimer);
    QObject::connect(timer, &QTimer::timeout, timer, [&screens, frames, last] {
        const ui::player::VisualizerView* page = screens.nowPlayingPage()->visualizer();
        const ui::player::VisualizerView* whole = screens.fullScreen()->view();
        const std::array<qint64, 4> now{page->paints(), whole->paints(), page->paintTime(), whole->paintTime()};
        const auto each = [&now, &last](size_t paints, size_t time) {
            const qint64 count = now.at(paints) - last->at(paints);
            return u"%1/s (%2 ms each)"_s.arg(count).arg(
                count > 0 ? static_cast<double>(now.at(time) - last->at(time)) / 1e6 / static_cast<double>(count) : 0.0, 0,
                'f', 2);
        };
        qInfo().noquote() << u"viz: frames %1/s, paints now playing %2, full screen %3"_s.arg(*frames).arg(each(0, 2),
                                                                                                        each(1, 3));
        *frames = 0;
        *last = now;
    });
    timer->start(1000);
}

} // namespace

bool openPlayerStep(ui::MainWindow& window, const QString& what)
{
    ui::player::PlayerScreens* screens = window.playerScreens();
    if (screens == nullptr) {
        return false;
    }
    ui::model::PlayerTools& tools = screens->tools();
    auto* fake = qobject_cast<ui::model::FakePlayerTools*>(&tools);
    if (what.startsWith(u"play-id:"_s)) {
        // A station of the list by its id, for measuring the real player.
        ui::model::Station station;
        station.id = what.section(u':', 1, 1);
        // play-id:<id>:<name>, so the bar shows a name and not the id.
        station.name = what.section(u':', 2).isEmpty() ? station.id : what.section(u':', 2);
        screens->player().setVolume(kQuiet);
        screens->player().play(station);
    } else if (what == u"viz-bars"_s) {
        tools.setVisualizerMode(ui::model::VisualizerMode::Bars);
    } else if (what == u"viz-wave"_s) {
        tools.setVisualizerMode(ui::model::VisualizerMode::Wave);
    } else if (what == u"viz-mirror"_s) {
        tools.setVisualizerMode(ui::model::VisualizerMode::Mirror);
    } else if (what == u"viz-glow"_s) {
        tools.setVisualizerMode(ui::model::VisualizerMode::Glow);
    } else if (what == u"viz-ring"_s) {
        tools.setVisualizerMode(ui::model::VisualizerMode::Ring);
    } else if (what == u"viz-lights"_s) {
        tools.setVisualizerMode(ui::model::VisualizerMode::Lights);
    } else if (what == u"viz-fade"_s) {
        tools.setVisualizerMode(ui::model::VisualizerMode::Fade);
    } else if (what == u"viz-off"_s) {
        tools.setVisualizerMode(ui::model::VisualizerMode::Off);
    } else if (what == u"viz-stats"_s) {
        watchVisualizer(*screens);
    } else if (what == u"nosong"_s && fake != nullptr) {
        ui::model::PlayingState state = fake->player().state();
        state.song = {};
        fake->player().setState(state);
        // A station that has never sent a title, as the mock draws it.
        window.library().clearSongHistory();
    } else if (what == u"recording"_s) {
        screens->nowPlayingPage()->recordButton()->click();
    } else if (what == u"streams"_s) {
        screens->nowPlayingPage()->openStreams();
    } else if (what == u"full"_s) {
        screens->openFullScreen(false);
    } else if (what == u"rest"_s) {
        screens->fullScreen()->rest();
    } else if (what == u"eq"_s) {
        tools.setEqualizerOn(true);
        screens->openEqualizer();
    } else if (what == u"eq-custom"_s) {
        tools.setEqualizerOn(true);
        tools.setBand(1, kHandMoved);
        screens->openEqualizer();
    } else if (what == u"eq-off"_s) {
        tools.setEqualizerOn(false);
        screens->openEqualizer();
    } else if (what == u"sleep"_s) {
        screens->openSleepMenu();
    } else if (what == u"sleep-on"_s) {
        tools.startSleep(kSleepMinutes);
        if (fake != nullptr) {
            fake->setSleepSecondsLeft(kSleepLeft);
        }
    } else if (what == u"sleep-other"_s) {
        screens->openSleepTime();
    } else if (what == u"alarm"_s) {
        screens->openAlarm();
    } else if (what == u"alarm-set"_s) {
        ui::player::AlarmSheet* sheet = screens->openAlarm();
        sheet->hour()->setValue(6);
        sheet->minute()->setValue(30);
        sheet->primaryButton()->click();
    } else if (what == u"alarm-on"_s) {
        tools.setAlarm(mockAlarm(tools));
    } else if (what == u"alarm-change"_s) {
        tools.setAlarm(mockAlarm(tools));
        screens->openAlarm();
    } else if (what == u"small"_s) {
        screens->openSmallPlayer();
    } else if (what == u"small-back"_s) {
        screens->backToWindow();
    } else if (what == u"full-leave"_s) {
        screens->closeFullScreen();
    } else if (what == u"minimise"_s) {
        window.showMinimized();
    } else if (what == u"restore"_s) {
        window.showNormal();
    } else {
        return false;
    }
    return true;
}

QWidget* playerGrabTarget(ui::MainWindow& window)
{
    ui::player::PlayerScreens* screens = window.playerScreens();
    if (screens != nullptr && screens->smallPlayer() != nullptr && screens->smallPlayer()->isVisible()) {
        return screens->smallPlayer();
    }
    return &window;
}

} // namespace radiobox::app
