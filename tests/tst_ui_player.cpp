// The player's screens on the fake player: Now playing from the player's state, the visualizer
// asking for frames only while one is on screen, the equalizer's bands to the player's tools and
// the bar, the sleep timer and the alarm with their words, the full screen and the small player.

#include "app/adapters/convert.h"
#include "app/adapters/player_tools_adapter.h"
#include "tk/ui/choices.h"
#include "tk/ui/overlays.h"
#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "tk/ui/testing.h"
#include "tk/ui/text.h"
#include "ui/look.h"
#include "ui/model/fake_data.h"
#include "ui/model/fake_player_tools.h"
#include "ui/model/sources.h"
#include "ui/parts/controls.h"
#include "ui/parts/menus.h"
#include "ui/parts/station_art.h"
#include "ui/parts/text_lines.h"
#include "ui/player/alarm_sheet.h"
#include "ui/player/equalizer_panel.h"
#include "ui/player/full_visualizer.h"
#include "ui/player/now_backdrop.h"
#include "ui/player/now_playing_page.h"
#include "ui/player/player_parts.h"
#include "ui/player/player_screens.h"
#include "ui/player/player_text.h"
#include "ui/player/sleep_menu.h"
#include "ui/player/small_player.h"
#include "ui/player/visualizer_looks.h"
#include "ui/player/visualizer_motion.h"
#include "ui/player/visualizer_view.h"
#include "ui/shell/main_window.h"
#include "ui/shell/playing_bar.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QComboBox>
#include <QElapsedTimer>
#include <QImage>
#include <QLabel>
#include <QMenu>
#include <QPaintEngine>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QTest>
#include <QTextDocumentFragment>
#include <QTimer>
#include <QToolButton>

#include <algorithm>
#include <array>
#include <ctime>
#include <limits>
#include <numbers>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#undef small // rpcndr.h's name for char; the tests use the word
#endif

using namespace Qt::StringLiterals;
using namespace radiobox::ui;
using radiobox::ui::model::VisualizerMode;

namespace {

/// Counts what a widget asks of the painter, drawing nothing.
class CountingEngine : public QPaintEngine
{
public:
    CountingEngine()
        : QPaintEngine(QPaintEngine::AllFeatures)
    {
    }
    bool begin(QPaintDevice* /*device*/) override { return true; }
    bool end() override { return true; }
    void updateState(const QPaintEngineState& /*state*/) override {}
    Type type() const override { return QPaintEngine::User; }
    void drawPixmap(const QRectF& /*r*/, const QPixmap& /*pm*/, const QRectF& /*sr*/) override { ++pictures; }
    void drawImage(const QRectF& /*r*/, const QImage& /*pm*/, const QRectF& /*sr*/,
                   Qt::ImageConversionFlags /*flags*/) override
    {
        ++pictures;
    }
    void drawTiledPixmap(const QRectF& /*r*/, const QPixmap& /*pixmap*/, const QPointF& /*s*/) override { ++pictures; }
    void drawLines(const QLineF* /*lines*/, int count) override { lines += count; }
    void drawLines(const QLine* /*lines*/, int count) override { lines += count; }
    void drawRects(const QRectF* /*rects*/, int count) override { shapes += count; }
    void drawRects(const QRect* /*rects*/, int count) override { shapes += count; }
    void drawPath(const QPainterPath& /*path*/) override { ++shapes; }
    void drawPolygon(const QPointF* /*points*/, int /*count*/, PolygonDrawMode /*mode*/) override { ++shapes; }
    void drawPolygon(const QPoint* /*points*/, int /*count*/, PolygonDrawMode /*mode*/) override { ++shapes; }
    void drawEllipse(const QRectF& /*r*/) override { ++shapes; }
    void drawEllipse(const QRect& /*r*/) override { ++shapes; }
    void drawPoints(const QPointF* /*points*/, int count) override { shapes += count; }
    void drawPoints(const QPoint* /*points*/, int count) override { shapes += count; }
    void drawTextItem(const QPointF& /*p*/, const QTextItem& /*textItem*/) override { ++shapes; }
    [[nodiscard]] int calls() const { return pictures + lines + shapes; }

    int pictures = 0;
    int lines = 0;
    int shapes = 0;
};

class CountingDevice : public QPaintDevice
{
public:
    explicit CountingDevice(QSize size)
        : m_size(size)
    {
    }
    ~CountingDevice() override = default;
    CountingDevice(const CountingDevice&) = delete;
    CountingDevice& operator=(const CountingDevice&) = delete;
    CountingDevice(CountingDevice&&) = delete;
    CountingDevice& operator=(CountingDevice&&) = delete;
    QPaintEngine* paintEngine() const override { return &engine; }

    mutable CountingEngine engine;

protected:
    int metric(PaintDeviceMetric metric) const override
    {
        switch (metric) {
        case PdmWidth:
            return m_size.width();
        case PdmHeight:
            return m_size.height();
        case PdmDpiX:
        case PdmDpiY:
        case PdmPhysicalDpiX:
        case PdmPhysicalDpiY:
            return 96;
        case PdmDevicePixelRatio:
            return 1;
        case PdmDevicePixelRatioScaled:
            return static_cast<int>(QPaintDevice::devicePixelRatioFScale());
        case PdmDepth:
            return 32;
        case PdmNumColors:
            return std::numeric_limits<int>::max();
        default:
            return QPaintDevice::metric(metric);
        }
    }

private:
    QSize m_size;
};

/// This thread's processor time: unlike the clock on the wall, other programs do not add to it.
qint64 threadNanoseconds()
{
#ifdef Q_OS_WIN
    FILETIME created{};
    FILETIME ended{};
    FILETIME kernel{};
    FILETIME user{};
    GetThreadTimes(GetCurrentThread(), &created, &ended, &kernel, &user);
    const auto ticks = [](const FILETIME& t) {
        return static_cast<qint64>((static_cast<quint64>(t.dwHighDateTime) << 32) | t.dwLowDateTime);
    };
    return (ticks(kernel) + ticks(user)) * 100; // 100 ns ticks
#else
    timespec now{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
    return (static_cast<qint64>(now.tv_sec) * 1'000'000'000) + now.tv_nsec;
#endif
}

struct Window
{
    model::FakeData data;
    model::FakePlayerTools tools{*data.player()};
    MainWindow window{Sources{*data.catalogue(), *data.library(), *data.player(), data.recordings(), &tools}};

    Window()
    {
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        data.apply(u"bar:playing"_s);
        QCoreApplication::processEvents();
    }

    [[nodiscard]] player::PlayerScreens& screens() const { return *window.playerScreens(); }
    [[nodiscard]] player::NowPlayingPage& page() const { return *screens().nowPlayingPage(); }

    void openNowPlaying()
    {
        window.openPlace(MainWindow::NowPlaying);
        QCoreApplication::processEvents();
    }

    [[nodiscard]] QStringList toasts() const
    {
        QStringList out;
        for (const tk::ui::Toast* toast : window.findChildren<tk::ui::Toast*>()) {
            if (toast->isVisible()) {
                out << toast->text();
            }
        }
        return out;
    }

    [[nodiscard]] QStringList shownLines(const QWidget* in) const
    {
        QStringList out;
        for (const Line* line : in->findChildren<Line*>()) {
            if (line->isVisibleTo(in) && !line->text().isEmpty()) {
                out << line->text();
            }
        }
        return out;
    }

    void faultless(QWidget* root = nullptr)
    {
        QTest::qWait(20);
        const QStringList faults = tk::ui::testing::allFaults(root != nullptr ? root : &window);
        QVERIFY2(faults.isEmpty(), qPrintable(faults.join(u'\n')));
    }
};

QAction* actionNamed(const QMenu* menu, const QString& name)
{
    for (QAction* action : menu->actions()) {
        if (action->objectName() == name) {
            return action;
        }
    }
    return nullptr;
}

} // namespace

class TstUiPlayer : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        tk::ui::init(*qApp, lookConfig());
        tk::ui::setAnimationsOff(true);
        tk::ui::setTheme(tk::ui::Theme::Dark);
    }

    void cleanup()
    {
        tk::ui::setAnimationsOff(true);
    }

    // The knob is whole at the first and the last value: it never runs past the slider's edge,
    // where it would be cut off (owner, 2026-12-21: the volume knob at 100 was half drawn).
    void sliderKnobsStayWholeAtBothEnds()
    {
        // The inked pixels along one line through the knob, beside (not on) the track.
        const auto span = [](QWidget* slider, bool across) {
            QImage img(slider->size(), QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::transparent);
            slider->render(&img, {}, {}, QWidget::DrawChildren);
            const int off = tk::ui::scaled(4);
            const int line = across ? (img.width() / 2) + off : (img.height() / 2) - off;
            const int length = across ? img.height() : img.width();
            int first = -1;
            int last = -1;
            for (int i = 0; i < length; ++i) {
                const QRgb px = across ? img.pixel(line, i) : img.pixel(i, line);
                if (qAlpha(px) > 128) {
                    first = first < 0 ? i : first;
                    last = i;
                }
            }
            return std::array<int, 3>{first, last, length};
        };

        LineSlider volume(110);
        volume.resize(volume.sizeHint());
        for (const int value : {0, 100}) {
            volume.setValue(value);
            const auto [first, last, length] = span(&volume, false);
            QVERIFY2(first > 0 && last < length - 1, qPrintable(u"volume %1: knob ink from %2 to %3 of %4"_s.arg(value).arg(first).arg(last).arg(length)));
        }

        player::BandSlider band;
        band.resize(band.sizeHint());
        for (const int value : {band.minimum(), band.maximum()}) {
            band.setValue(value);
            const auto [first, last, length] = span(&band, true);
            QVERIFY2(first > 0 && last < length - 1, qPrintable(u"band %1: knob ink from %2 to %3 of %4"_s.arg(value).arg(first).arg(last).arg(length)));
        }

        // A press on the knob's centre at either end gives that end's value.
        const int half = tk::ui::scaled(12) / 2;
        QTest::mouseClick(&volume, Qt::LeftButton, {}, QPoint(volume.width() - half, volume.height() / 2));
        QCOMPARE(volume.value(), 100);
        QTest::mouseClick(&volume, Qt::LeftButton, {}, QPoint(half, volume.height() / 2));
        QCOMPARE(volume.value(), 0);
    }

    void words()
    {
        QCOMPARE(player::clockText(24 * 60 + 10), u"24:10"_s);
        QCOMPARE(player::clockText(65 * 60), u"1:05:00"_s);
        QCOMPARE(player::clockText(0), u"00:00"_s);
        QCOMPARE(player::minutesText(15), u"15 minutes"_s);
        QCOMPARE(player::minutesText(60), u"1 hour"_s);
        QCOMPARE(player::minutesText(120), u"2 hours"_s);
        QCOMPARE(player::minutesText(90), u"90 minutes"_s);
        QCOMPARE(player::daysText(0x1F), u"weekdays"_s);
        QCOMPARE(player::daysText(0x60), u"weekends"_s);
        QCOMPARE(player::daysText(0x7F), u"every day"_s);
        QCOMPARE(player::daysText(0x15), u"Monday, Wednesday and Friday"_s);
        QCOMPARE(player::daysText(0x01), u"Monday"_s);
        QCOMPARE(player::daysText(0), QString());
        QCOMPARE(player::bandText(32), u"32"_s);
        QCOMPARE(player::bandText(1000), u"1k"_s);
        QCOMPARE(player::bandText(16000), u"16k"_s);
        QCOMPARE(player::gainText(3), u"+3"_s);
        QCOMPARE(player::gainText(0), u"0"_s);
        QCOMPARE(player::gainText(-1), u"-1"_s);

        model::AlarmState alarm;
        alarm.enabled = true;
        alarm.station = model::FakeData::station(u"sunr"_s);
        QCOMPARE(player::alarmSetText(alarm), u"Alarm set: Sunrise Bhakti at 06:30 on weekdays."_s);
        QCOMPARE(player::alarmMenuText(alarm), u"Alarm 06:30, weekdays"_s);
        alarm.days = 0x7F;
        QCOMPARE(player::alarmSetText(alarm), u"Alarm set: Sunrise Bhakti at 06:30 every day."_s);
    }

    void nextRing()
    {
        model::AlarmState alarm;
        alarm.enabled = true;
        // Friday 2026-12-18 at 07:00: the next weekday ring is Monday at 06:30.
        const QDateTime friday(QDate(2026, 12, 18), QTime(7, 0));
        QCOMPARE(player::nextRing(alarm, friday), QDateTime(QDate(2026, 12, 21), QTime(6, 30)));
        const QDateTime early(QDate(2026, 12, 18), QTime(5, 0));
        QCOMPARE(player::nextRing(alarm, early), QDateTime(QDate(2026, 12, 18), QTime(6, 30)));
        alarm.enabled = false;
        QVERIFY(!player::nextRing(alarm, friday).isValid());
        alarm.enabled = true;
        alarm.days = 0;
        QVERIFY(!player::nextRing(alarm, friday).isValid());
    }

    void streamWords()
    {
        radiobox::services::StreamFacts facts;
        facts.codec = u"AAC"_s;
        facts.bitrateKbps = 192;
        facts.sampleRateHz = 44100;
        facts.channels = 2;
        using radiobox::app::PlayerToolsAdapter;
        QCOMPARE(PlayerToolsAdapter::streamText(facts, true), u"AAC · 192 kbps · 44.1 kHz stereo"_s);
        QCOMPARE(PlayerToolsAdapter::streamText(facts, false), u"AAC · 192 kbps · stereo"_s);
        facts.sampleRateHz = 48000;
        facts.channels = 1;
        QCOMPARE(PlayerToolsAdapter::streamText(facts, true), u"AAC · 192 kbps · 48 kHz mono"_s);
        QCOMPARE(PlayerToolsAdapter::streamText({}, true), QString());
        QCOMPARE(PlayerToolsAdapter::stylesText(u"jazz,Bebop, vocal jazz,swing,jazz"_s), u"Jazz, bebop, vocal jazz"_s);
        QCOMPARE(PlayerToolsAdapter::stylesText({}), QString());
        // How a station sends its sound is not a style.
        QCOMPARE(PlayerToolsAdapter::stylesText(u"hls,m3u8,chanson"_s), u"Chanson"_s);
        QCOMPARE(radiobox::app::convert::styleLine(u"aac,jazz,320kbps"_s), u"Jazz"_s);
        QCOMPARE(radiobox::app::convert::styleLine(u"128k,pop, 64 kbps,dance"_s), u"Pop, Dance"_s);
        // Where a station is, its language and words about the station are no style either: as
        // Browse leaves them out (real stations read "United states, usa, wi" and
        // "It, italy, western-europe").
        QCOMPARE(PlayerToolsAdapter::stylesText(u"united states,usa,wi,jazz"_s), u"Jazz"_s);
        QCOMPARE(PlayerToolsAdapter::stylesText(u"wisconsin,jazz"_s, {u"Wisconsin"_s}), u"Jazz"_s);
        QCOMPARE(radiobox::app::convert::styleLine(u"hip hop,metadata"_s), u"Hip hop"_s);
        QCOMPARE(PlayerToolsAdapter::stylesText(u"it,italy,western-europe,italian,dance"_s), u"Dance"_s);
        QCOMPARE(radiobox::app::convert::styleLine(u"co,colombia,south-america,salsa,vallenato"_s), u"Salsa, Vallenato"_s);
        QCOMPARE(radiobox::app::convert::styleLine(u"fm,radio,news,talk"_s), u"News, Talk"_s);
        // Short styles and decades stay.
        QCOMPARE(radiobox::app::convert::styleLine(u"rnb,80s,latin"_s), u"Rnb, 80s"_s);
    }

    void nowPlayingShowsTheSong()
    {
        Window w;
        w.openNowPlaying();
        const QStringList lines = w.shownLines(&w.page());
        QVERIFY2(lines.contains(u"Blue Hour in Lyon"_s), qPrintable(lines.join(u", ")));
        QVERIFY(lines.contains(u"Camille Darcy Trio"_s));
        QVERIFY(lines.contains(u"Jazz Cellar"_s));
        QVERIFY(lines.contains(u"Lyon, France"_s));
        QVERIFY(lines.contains(u"French"_s));
        QCOMPARE(w.page().streamButton()->text(), u"AAC · 192 kbps · 44.1 kHz stereo"_s);
        QVERIFY(w.page().streamButton()->isEnabled());
        QCOMPARE(w.page().earlierCount(), 2);
        QCOMPARE(w.page().recordButton()->text(), u"Record"_s);
        QVERIFY(!w.page().recordButton()->toolTip().contains(u"once"_s));
        // Grey while the station connects, and says why.
        w.data.apply(u"bar:connecting"_s);
        QCoreApplication::processEvents();
        QVERIFY(!w.page().recordButton()->isEnabled());
        QVERIFY(w.page().recordButton()->toolTip().contains(u"Record, once the station plays"_s));
        // With no station at all there is no "the station" to wait for.
        w.data.apply(u"bar:nothing"_s);
        QCoreApplication::processEvents();
        QVERIFY(w.page().recordButton()->toolTip().contains(u"Record, once a station plays"_s));
        auto* website = w.page().findChild<QAbstractButton*>(u"website"_s);
        auto* more = w.page().findChild<QAbstractButton*>(u"more"_s);
        QVERIFY(website != nullptr && more != nullptr);
        QCOMPARE(website->toolTip(), u"Website, once a station plays"_s);
        QCOMPARE(more->toolTip(), u"More, once a station plays"_s);
        w.faultless();
    }

    void nowPlayingWithoutASong()
    {
        Window w;
        w.openNowPlaying();
        model::PlayingState state = w.data.player()->state();
        state.song = {};
        w.data.player()->setState(state);
        QCoreApplication::processEvents();
        // It named a song a moment ago: it is between names, as on a jingle (owner's station,
        // 2026-12-20: "does not say what it plays" above the songs it had named).
        QVERIFY2(w.shownLines(&w.page()).contains(u"Waiting for the station to name the song"_s),
                 qPrintable(w.shownLines(&w.page()).join(u", ")));
        // Another station, never heard naming a song.
        state.station.id = u"never-named"_s;
        w.data.player()->setState(state);
        w.data.library()->clearSongHistory();
        QCoreApplication::processEvents();
        const QStringList lines = w.shownLines(&w.page());
        QVERIFY2(lines.contains(u"This station does not say what it plays"_s), qPrintable(lines.join(u", ")));
        QVERIFY(!lines.contains(u"Blue Hour in Lyon"_s));
        QCOMPARE(w.page().earlierCount(), 0);
        // No song to copy or look up: those buttons go.
        for (const QPushButton* button : w.page().findChildren<QPushButton*>()) {
            if (button->text() == u"Copy song"_s || button->text() == u"Search the web"_s) {
                QVERIFY(!button->isVisible());
            }
        }
        w.page().recordButton()->click();
        QCoreApplication::processEvents();
        QVERIFY(w.data.player()->state().recording);
        QCOMPARE(w.page().recordButton()->text(), u"Stop recording"_s);
        w.faultless();
    }

    void notAnsweringSaysWhy()
    {
        Window w;
        w.openNowPlaying();
        const std::array<std::pair<model::PlayingState::Why, QString>, 4> cases{{
            {model::PlayingState::Why::NoAnswer, u"This station is not answering."_s},
            {model::PlayingState::Why::Refused, u"This station refused the connection."_s},
            {model::PlayingState::Why::Gone, u"This station's address no longer works."_s},
            {model::PlayingState::Why::NoSound, u"This station's address gives no sound."_s},
        }};
        for (const auto& [why, words] : cases) {
            model::PlayingState state = w.data.player()->state();
            state.phase = model::PlayingState::Phase::NotAnswering;
            state.song = {};
            state.why = why;
            w.data.player()->setState(state);
            QCoreApplication::processEvents();
            // The bar and Now playing say the same.
            QVERIFY2(w.shownLines(&w.window).count(words) >= 2, qPrintable(w.shownLines(&w.window).join(u", ")));
        }
        w.faultless();
    }

    // The visualizer lies behind the page and takes no room (design Backdrop, 2026-12-21): in a
    // short window the earlier songs stay in their column beside the song, the page scrolling to
    // what does not fit; only a page too narrow for three columns puts them under the song.
    void earlierSongsStayBesideTheSongInAShortWindow()
    {
        Window w;
        w.openNowPlaying();
        auto* earlier = w.page().findChild<QWidget*>(u"earlier"_s);
        auto* song = w.page().findChild<QWidget*>(u"nowMain"_s);
        auto* title = w.page().findChild<QWidget*>(u"songTitle"_s);
        QVERIFY(earlier != nullptr && song != nullptr && title != nullptr);
        const auto top = [](const QWidget* part) { return part->mapTo(part->window(), QPoint()).y(); };
        const auto left = [](const QWidget* part) { return part->mapTo(part->window(), QPoint()).x(); };
        const auto beside = [&] {
            return left(earlier) > left(title) + (title->width() / 2) && top(earlier) < top(song) + song->height();
        };
        const auto under = [&] { return top(earlier) >= top(song) + song->height(); };
        QVERIFY(beside());
        QCOMPARE(w.page().earlierCount(), 2);
        w.window.resize(1280, 520);
        QCoreApplication::processEvents();
        QTRY_VERIFY(beside());
        QCOMPARE(w.page().earlierCount(), 2);
        // Too narrow for three columns: under the song, with as many songs.
        w.window.resize(860, 700);
        QCoreApplication::processEvents();
        QTRY_VERIFY2(under(), qPrintable(u"%1 %2"_s.arg(top(earlier)).arg(top(song) + song->height())));
        QCOMPARE(w.page().earlierCount(), 2);
        // And back beside the song when the window grows.
        w.window.resize(1280, 800);
        QCoreApplication::processEvents();
        QTRY_VERIFY(beside());
        w.faultless();
    }

    // In a short window the visualizer stays whole in sight under the song, whatever the song
    // brings: a cover with its "Cover from" line under it did push it down past the bottom
    // (owner, 2026-12-21). The earlier songs still scroll under it.
    void shortWindowKeepsTheVisualizerInSight()
    {
        Window w;
        w.openNowPlaying();
        auto* viz = w.page().findChild<QWidget*>(u"visualizerHolder"_s);
        QVERIFY(viz != nullptr);
        QTemporaryDir dir;
        const QString cover = dir.filePath(u"cover.png"_s);
        QImage picture(300, 300, QImage::Format_RGB32);
        picture.fill(QColor(70, 130, 170));
        QVERIFY(picture.save(cover));
        const auto inSight = [&w, viz] {
            const int bottom = viz->mapTo(w.page().viewport(), QPoint(0, viz->height())).y();
            return bottom <= w.page().viewport()->height() && viz->height() > 0;
        };
        // Every height a window is dragged through, in a window just wider than narrow and a
        // wide one, with the looks that stand on the bar and the ones in the middle (owner,
        // 2026-12-21: about 600 px high pushed the Mirror and the Ring down too).
        // The owner's two windows first.
        QList<QSize> sizes{QSize(1040, 600), QSize(1130, 610)};
        for (const int wide : {1050, 1280}) {
            for (int high = 500; high <= 820; high += 20) {
                sizes << QSize(wide, high);
            }
        }
        for (const QSize size : sizes) {
          for (const VisualizerMode look : {VisualizerMode::Mirror, VisualizerMode::Ring, VisualizerMode::Bars}) {
            w.tools.setVisualizerMode(look);
            w.window.resize(size);
            QCoreApplication::processEvents();
            model::PlayingState state = w.data.player()->state();
            state.song.coverFile.clear();
            w.data.player()->setState(state);
            QCoreApplication::processEvents();
            // Once the page has settled: a layout takes a few passes.
            QTRY_VERIFY2(inSight(), qPrintable(u"no cover at %1x%2, look %3"_s.arg(size.width()).arg(size.height()).arg(int(look))));
            state.song.coverFile = cover;
            state.song.coverFrom = u"iTunes"_s;
            w.data.player()->setState(state);
            QCoreApplication::processEvents();
            QVERIFY(w.shownLines(&w.page()).contains(u"Cover from iTunes"_s) ||
                    std::ranges::any_of(w.page().findChildren<QLabel*>(), [](const QLabel* l) { return l->isVisible() && l->text() == u"Cover from iTunes"_s; }));
            QTRY_VERIFY2(inSight(), qPrintable(u"with a cover at %1x%2: visualizer %3 to %4, viewport %5"_s.arg(size.width()).arg(size.height())
                                               .arg(viz->mapTo(w.page().viewport(), QPoint()).y()).arg(viz->mapTo(w.page().viewport(), QPoint(0, viz->height())).y())
                                               .arg(w.page().viewport()->height())));
          }
        }
        w.faultless();
    }

    // The earlier songs fill the room under their label, in a narrow window too (owner,
    // 2026-12-20: one song where several fit), and as many with the visualizer on as off: it lies
    // behind the page and takes no room from them (design Backdrop, 2026-12-21).
    void earlierSongsFillTheRoomWhateverTheVisualizer()
    {
        Window w;
        w.window.resize(860, 760);
        w.openNowPlaying();
        QCoreApplication::processEvents();
        const int on = w.page().earlierCount();
        QVERIFY2(on > 1, qPrintable(QString::number(on)));
        // And none falls below the window: the page does not scroll for them.
        QTRY_COMPARE(w.page().verticalScrollBar()->maximum(), 0);
        w.tools.setVisualizerMode(VisualizerMode::Off);
        QCoreApplication::processEvents();
        QCOMPARE(w.page().earlierCount(), on);
        QTRY_COMPARE(w.page().verticalScrollBar()->maximum(), 0);
        w.tools.setVisualizerMode(VisualizerMode::Bars);
        QCoreApplication::processEvents();
        QCOMPARE(w.page().earlierCount(), on);
        w.faultless();
    }

    // Every look lies behind the lower part of the page, across its width, standing on the
    // playing bar, under the page's words, which the pointer reaches through it; the song's part
    // stays where it is whatever the look, as it takes no room (design Backdrop, 2026-12-21,
    // where Bars and Glow stood on the playing bar and the others in the room left, 2026-12-19).
    void theVisualizerLiesBehindTheLowerPage()
    {
        Window w;
        w.openNowPlaying();
        w.window.resize(1280, 1200);
        QCoreApplication::processEvents();
        auto* viz = w.page().findChild<QWidget*>(u"visualizerHolder"_s);
        auto* bar = w.window.findChild<QWidget*>(u"playingBar"_s);
        auto* song = w.page().findChild<QWidget*>(u"nowMain"_s);
        QVERIFY(viz != nullptr && bar != nullptr && song != nullptr);
        const auto at = [](const QWidget* part) { return QRect(part->mapTo(part->window(), QPoint()), part->size()); };
        const QRect songAt = at(song);
        const QWidget* view = w.page().viewport();
        const QRect viewAt = at(view);
        for (int index = 0; index < 7; ++index) {
            w.page().visualizerChoice()->setCurrent(index);
            QCoreApplication::processEvents();
            const QRect box = at(viz);
            const QByteArray where = u"look %1: %2,%3 %4x%5 in %6,%7 %8x%9"_s.arg(index)
                                         .arg(box.x()).arg(box.y()).arg(box.width()).arg(box.height())
                                         .arg(viewAt.x()).arg(viewAt.y()).arg(viewAt.width()).arg(viewAt.height())
                                         .toUtf8();
            QVERIFY2(std::abs(at(bar).top() - box.bottom() - 1) <= 1, where.constData());
            QVERIFY2(box.width() >= songAt.width() * 9 / 10, where.constData());
            QVERIFY2(box.top() >= viewAt.top() + (viewAt.height() / 4), where.constData());
            QCOMPARE(at(song), songAt);
            QVERIFY(viz->testAttribute(Qt::WA_TransparentForMouseEvents));
            QVERIFY(view->children().indexOf(viz) < view->children().indexOf(w.page().widget()));
        }
        w.faultless();
    }

    // The window takes the colours of the picture shown (design Backdrop, 2026-12-21): a red
    // cover gives a red backdrop and a blue one a blue backdrop, behind the top bar too; a grey
    // picture a grey one. Only Now playing has it; the other places keep their ground.
    void theWindowTakesTheCoversColours()
    {
        QImage grey(16, 16, QImage::Format_RGB32);
        grey.fill(tk::ui::tokens().muted);
        QVERIFY(player::NowBackdrop::coloursOf(grey).colourful < 0.05);

        Window w;
        w.openNowPlaying();
        QWidget* ground = w.window.sheetHost();
        player::NowBackdrop* backdrop = w.page().backdrop();
        QVERIFY(ground != nullptr && backdrop != nullptr && backdrop->isShown());
        QTemporaryDir dir;
        const auto hueAtTheTop = [&](const QColor& colour, const QString& name) {
            QImage cover(64, 64, QImage::Format_RGB32);
            cover.fill(colour);
            const QString file = dir.filePath(name);
            cover.save(file);
            model::PlayingState state = w.data.player()->state();
            state.song.coverFile = file;
            w.data.player()->setState(state);
            QCoreApplication::processEvents();
            // Above the search field, where nothing else is drawn.
            const QImage shown = w.window.grab(QRect(ground->mapTo(&w.window, QPoint(4, 4)), QSize(4, 4))).toImage();
            return shown.pixelColor(1, 1);
        };
        const QColor red = hueAtTheTop(QColor::fromHsv(0, 220, 220), u"red.png"_s);
        const QColor blue = hueAtTheTop(QColor::fromHsv(225, 220, 220), u"blue.png"_s);
        qInfo() << "the top of the window: red cover" << red.name() << "blue cover" << blue.name();
        QVERIFY2(red.red() > red.blue() + 10, qPrintable(red.name()));
        QVERIFY2(blue.blue() > blue.red() + 10, qPrintable(blue.name()));
        QCOMPARE(std::abs(backdrop->colours().first - (225.0 / 360.0)) < 0.02, true);

        // Painted once for the size: the visualizer's frames repaint over it, never make it again.
        const qint64 made = backdrop->picture(ground->size(), ground->devicePixelRatioF()).cacheKey();
        for (int i = 0; i < 5; ++i) {
            w.page().visualizer()->repaint();
        }
        QCOMPARE(backdrop->picture(ground->size(), ground->devicePixelRatioF()).cacheKey(), made);

        // Another place: the page's own ground again.
        w.window.openPlace(MainWindow::Home);
        QCoreApplication::processEvents();
        QVERIFY(!backdrop->isShown());
        const QImage home = ground->grab(QRect(0, ground->height() - 8, 8, 8)).toImage();
        QCOMPARE(home.pixelColor(2, 2), tk::ui::tokens().bg);
        w.faultless();
    }

    // The visualizer shows dimmed behind the words, and fades out toward its top, into the
    // backdrop (design Backdrop, 2026-12-21): what the window shows at the top of its box is the
    // backdrop alone, and at its foot a loud bar is dimmed by the veil.
    void theVisualizerIsDimmedBehindThePage()
    {
        tk::ui::setAnimationsOff(false);
        Window w;
        // Tall enough that no words lie over the top of its box.
        w.window.resize(1280, 1000);
        w.openNowPlaying();
        w.page().visualizerChoice()->setCurrent(0);
        QCoreApplication::processEvents();
        auto* veil = w.page().findChild<player::BackdropVeil*>();
        QVERIFY(veil != nullptr && veil->isVisible());
        QVERIFY(veil->strength() > 0.2 && veil->strength() < 0.6);
        player::VisualizerView* view = w.page().visualizer();
        QCOMPARE(veil->geometry(), view->geometry());
        QElapsedTimer settling;
        settling.start();
        while (settling.elapsed() < 800) {
            view->showLevels(QList<float>(64, 1.0F));
            view->repaint();
            QTest::qWait(16);
        }
        QWidget* ground = w.window.sheetHost();
        const QImage& backdrop = w.page().backdrop()->picture(ground->size(), ground->devicePixelRatioF());
        const QImage shown = w.window.grab().toImage().convertToFormat(QImage::Format_RGB32);
        const qreal ratio = shown.devicePixelRatio();
        const auto onScreen = [&](const QPoint& inView) { return shown.pixelColor((QPointF(view->mapTo(&w.window, inView)) * ratio).toPoint()); };
        const auto behind = [&](const QPoint& inView) {
            return backdrop.pixelColor((QPointF(view->mapTo(ground, inView)) * backdrop.devicePixelRatio()).toPoint());
        };
        const auto apart = [](const QColor& a, const QColor& b) {
            return std::max({std::abs(a.red() - b.red()), std::abs(a.green() - b.green()), std::abs(a.blue() - b.blue())});
        };
        // At the top of the box, the backdrop alone.
        int sameAtTop = 0;
        for (int x = 4; x < view->width() - 4; x += 16) {
            sameAtTop += apart(onScreen(QPoint(x, 1)), behind(QPoint(x, 1))) <= 3 ? 1 : 0;
        }
        QVERIFY2(sameAtTop >= (view->width() - 8) / 16 - 1, qPrintable(QString::number(sameAtTop)));
        // Low in the box, the look shows by the veil's strength: the backdrop, and that share of
        // the way from it to the look as the view draws it alone.
        const QImage alone = view->grab().toImage();
        const qreal strength = veil->strength();
        int looked = 0;
        int asDimmed = 0;
        for (int x = 2; x < view->width() - 2; x += 5) {
            const QPoint low(x, view->height() * 4 / 5);
            const QColor look = alone.pixelColor((QPointF(low) * alone.devicePixelRatio()).toPoint());
            if (look.alphaF() < 0.6F) {
                continue;
            }
            ++looked;
            const QColor back = behind(low);
            const qreal share = strength * static_cast<qreal>(look.alphaF());
            const auto towards = [share](int from, int to) { return qRound(from + (share * (to - from))); };
            const QColor expected(towards(back.red(), look.red()), towards(back.green(), look.green()),
                                  towards(back.blue(), look.blue()));
            asDimmed += apart(onScreen(low), expected) <= 8 ? 1 : 0;
        }
        qInfo() << "low in the box:" << looked << "points of the look," << asDimmed << "dimmed by" << strength;
        QVERIFY(looked > 20);
        QVERIFY2(asDimmed >= looked * 9 / 10, qPrintable(u"%1 of %2"_s.arg(asDimmed).arg(looked)));
    }

    void aVeryLongTitleKeepsTheLayout()
    {
        Window w;
        w.openNowPlaying();
        const int wide = w.page().width();
        model::PlayingState state = w.data.player()->state();
        state.song.artist = u"Long Artist"_s;
        state.song.title = QString(4000, u'a');
        w.data.player()->setState(state);
        QCoreApplication::processEvents();
        QCOMPARE(w.window.width(), 1280);
        QCOMPARE(w.page().width(), wide);
        w.screens().openFullScreen(false);
        QCoreApplication::processEvents();
        QCOMPARE(w.screens().fullScreen()->width(), w.window.width());
        w.screens().closeFullScreen();
        w.faultless();
    }

    void streamsMenu()
    {
        Window w;
        w.openNowPlaying();
        QMenu* menu = w.page().openStreams();
        QVERIFY(menu != nullptr);
        QStringList items;
        QAction* checked = nullptr;
        for (QAction* action : menu->actions()) {
            if (action->isCheckable()) {
                items << action->text();
                if (action->isChecked()) {
                    checked = action;
                }
            }
        }
        QCOMPARE(items, (QStringList{u"AAC · 192 kbps · stereo"_s, u"MP3 · 128 kbps"_s, u"AAC · 48 kbps · for slow internet"_s}));
        QVERIFY(checked != nullptr && checked->text().startsWith(u"AAC · 192"_s));
        menu->actions().at(menu->actions().indexOf(checked) + 1)->trigger();
        menu->close();
        QCoreApplication::processEvents();
        QVERIFY(w.page().streamButton()->text().startsWith(u"MP3 · 128 kbps"_s));

        // Its note names a "next" only when there is one.
        const auto noteOf = [](const QMenu* shown) {
            const auto* note = shown->findChild<QWidget*>(u"menuNote"_s);
            const QLabel* words = note != nullptr ? note->findChild<QLabel*>() : nullptr;
            return words != nullptr ? QTextDocumentFragment::fromHtml(words->text()).toPlainText() : QString();
        };
        menu = w.page().openStreams();
        QCOMPARE(noteOf(menu), u"If one stops answering, Radiobox moves to the next by itself."_s);
        menu->close();
        w.data.player()->play(model::FakeData::station(u"gold"_s));
        QCoreApplication::processEvents();
        menu = w.page().openStreams();
        QVERIFY(menu != nullptr);
        QCOMPARE(noteOf(menu), u"If it stops answering, Radiobox connects again by itself."_s);
        menu->close();
    }

    void visualizerChoiceIsKept()
    {
        Window w;
        w.openNowPlaying();
        QVERIFY(w.page().visualizer()->isVisible());
        QVERIFY(w.page().fullScreenButton()->isVisible());
        // Bars, Wave, Mirror, Glow, Ring, Lights, Fade, Off.
        QCOMPARE(w.page().visualizerChoice()->group()->buttons().size(), 8);
        QCOMPARE(w.page().visualizerChoice()->segment(2)->text(), u"Mirror"_s);
        QCOMPARE(w.page().visualizerChoice()->segment(3)->text(), u"Glow"_s);
        QCOMPARE(w.page().visualizerChoice()->segment(4)->text(), u"Ring"_s);
        QCOMPARE(w.page().visualizerChoice()->segment(5)->text(), u"Lights"_s);
        QCOMPARE(w.page().visualizerChoice()->segment(6)->text(), u"Fade"_s);
        w.page().visualizerChoice()->setCurrent(7);
        QCoreApplication::processEvents();
        QCOMPARE(w.tools.visualizerMode(), VisualizerMode::Off);
        QVERIFY(!w.page().visualizer()->isVisible());
        QVERIFY(!w.page().fullScreenButton()->isVisible());
        w.tools.setVisualizerMode(VisualizerMode::Wave);
        QCoreApplication::processEvents();
        QCOMPARE(w.page().visualizerChoice()->current(), 1);
        QVERIFY(w.page().visualizer()->isVisible());
    }

    // The taskbar shows the window's title: it names what plays, and only the app when nothing does.
    void theWindowTitleSaysWhatPlays()
    {
        Window w;
        const model::PlayingState playing = w.data.player()->state();
        QVERIFY(playing.isActive());
        QVERIFY(!playing.song.isEmpty());
        QCOMPARE(w.window.windowTitle(),
                 playing.song.line() + u" \u00B7 "_s + playing.station.name + u" - Radiobox"_s);
        w.data.apply(u"bar:nosong"_s);
        QCoreApplication::processEvents();
        QCOMPARE(w.window.windowTitle(), w.data.player()->state().station.name + u" - Radiobox"_s);
        w.data.apply(u"bar:stopped"_s);
        QCoreApplication::processEvents();
        QCOMPARE(w.window.windowTitle(), u"Radiobox"_s);
    }

    void narrowWindowFoldsTheChoiceIntoADropDown()
    {
        Window w;
        // Twice: the wide layout holds the first step above its own least width; a window dragged
        // narrower passes through the narrow layout first.
        // A window dragged narrower passes through several sizes: the page settles on its narrow
        // form's least width on the way.
        w.openNowPlaying();
        for (int i = 0; i < 3; ++i) {
            w.window.resize(760, 560);
            QCoreApplication::processEvents();
        }
        QCoreApplication::processEvents();
        QCOMPARE(w.window.width(), 760);
        QComboBox* list = w.page().visualizerList();
        QVERIFY(list != nullptr);
        // The segments leave the title "Now ..."; the drop-down names the look instead.
        QVERIFY(!w.page().visualizerChoice()->isVisible());
        QVERIFY(list->isVisible());
        QVERIFY(w.page().fullScreenButton()->isVisible());
        QCOMPARE(list->count(), 8);
        QCOMPARE(list->accessibleName(), u"Visualizer"_s);
        QCOMPARE(list->currentIndex(), static_cast<int>(w.tools.visualizerMode()));
        const auto* title = w.page().head()->findChild<tk::ui::ElidedLabel*>();
        QVERIFY(title != nullptr);
        QVERIFY2(!title->isCut(), "the title is cut in the narrowest window");
        list->setCurrentIndex(4);
        Q_EMIT list->activated(4);
        QCOMPARE(w.tools.visualizerMode(), VisualizerMode::Ring);
        w.tools.setVisualizerMode(VisualizerMode::Wave);
        QCOMPARE(list->currentIndex(), 1);
        w.faultless();

        // Just wide enough not to be narrow, with the side rail open, the segments would cut the
        // title to "Now pl..." (owner, 2026-12-21): the drop-down stays, the title whole. Every
        // width from there up keeps the title whole.
        w.window.resize(1100, 700);
        QCoreApplication::processEvents();
        QVERIFY(list->isVisible());
        for (int wide = 1000; wide <= 1600; wide += 40) {
            w.window.resize(wide, 700);
            QCoreApplication::processEvents();
            QVERIFY2(!title->isCut(), qPrintable(u"the title is cut at %1 px"_s.arg(wide)));
        }
        // In a wide window the segments come back.
        w.window.resize(1400, 800);
        QCoreApplication::processEvents();
        QVERIFY(w.page().visualizerChoice()->isVisible());
        QVERIFY(!list->isVisible());
        QCOMPARE(w.page().visualizerChoice()->current(), 1);
    }

    void visualizerStopsWhenHidden()
    {
        tk::ui::setAnimationsOff(false);
        Window w;
        QVERIFY(!w.tools.isVisualizerRunning());
        w.openNowPlaying();
        QVERIFY(w.tools.isVisualizerRunning());
        QTRY_VERIFY(w.tools.framesSent() > 2);
        QVERIFY(!w.page().visualizer()->levels().isEmpty());

        // Another place: nothing shows the bars, no frames come.
        w.window.openPlace(MainWindow::Home);
        QCoreApplication::processEvents();
        QVERIFY(!w.tools.isVisualizerRunning());
        const int frames = w.tools.framesSent();
        QTest::qWait(150);
        QCOMPARE(w.tools.framesSent(), frames);

        // Back, then switched off.
        w.openNowPlaying();
        QVERIFY(w.tools.isVisualizerRunning());
        w.tools.setVisualizerMode(VisualizerMode::Off);
        QCoreApplication::processEvents();
        QVERIFY(!w.tools.isVisualizerRunning());
        w.tools.setVisualizerMode(VisualizerMode::Bars);
        QCoreApplication::processEvents();
        QVERIFY(w.tools.isVisualizerRunning());

        // Minimised.
        w.window.setWindowState(Qt::WindowMinimized);
        QCoreApplication::processEvents();
        QVERIFY(!w.tools.isVisualizerRunning());
        w.window.setWindowState(Qt::WindowNoState);
        w.window.show();
        QCoreApplication::processEvents();
        QVERIFY(w.tools.isVisualizerRunning());

        // The full screen over Now playing: one view asks, the covered one does not draw.
        w.screens().openFullScreen(false);
        QCoreApplication::processEvents();
        QVERIFY(w.tools.isVisualizerRunning());
        QVERIFY(w.screens().fullScreen()->view()->wantsFrames());
        QVERIFY(!w.page().visualizer()->wantsFrames());
        w.screens().closeFullScreen();
        QCoreApplication::processEvents();
        QVERIFY(w.page().visualizer()->wantsFrames());
    }

    void fullScreenAndItsKeys()
    {
        Window w;
        w.openNowPlaying();
        QTest::keyClick(&w.window, Qt::Key_F11);
        QCoreApplication::processEvents();
        QVERIFY(w.screens().isFullScreen());
        QVERIFY(w.window.windowState().testFlag(Qt::WindowFullScreen));
        player::FullVisualizer* full = w.screens().fullScreen();
        QCOMPARE(full->geometry(), w.window.rect());
        QVERIFY(w.shownLines(full).contains(u"Blue Hour in Lyon"_s));
        QVERIFY(w.shownLines(full).contains(u"Camille Darcy Trio · Jazz Cellar"_s));
        // The song's cover under the bars, as in Now playing, not the song's tile.
        QTemporaryDir covers;
        QImage red(64, 64, QImage::Format_RGB32);
        red.fill(QColor(200, 20, 20));
        const QString coverFile = covers.filePath(u"cover.png"_s);
        QVERIFY(red.save(coverFile));
        model::PlayingState state = w.data.player()->state();
        state.song.coverFile = coverFile;
        w.data.player()->setState(state);
        QCoreApplication::processEvents();
        auto* art = full->findChild<QWidget*>(u"nowArt"_s);
        QVERIFY(art != nullptr && art->isVisible());
        const QImage shown = art->grab().toImage();
        QCOMPARE(QColor(shown.pixel(shown.width() / 2, shown.height() / 2)), QColor(200, 20, 20));

        // At rest the top and the pointer go; a move brings them back.
        full->rest();
        QVERIFY(full->isAtRest());
        QVERIFY(!full->backButton()->isVisible());
        QTest::mouseMove(full, QPoint(50, 50));
        QCoreApplication::processEvents();
        QVERIFY(!full->isAtRest());
        QVERIFY(full->backButton()->isVisible());

        // Esc leaves the full screen only, not Now playing.
        QTest::keyClick(full, Qt::Key_Escape);
        QCoreApplication::processEvents();
        QVERIFY(!w.screens().isFullScreen());
        QVERIFY(!w.window.windowState().testFlag(Qt::WindowFullScreen));
        QCOMPARE(w.window.currentPlace(), int(MainWindow::NowPlaying));

        // The choice made there holds in Now playing too.
        w.screens().openFullScreen(false);
        full->choice()->setCurrent(1);
        QCOMPARE(w.tools.visualizerMode(), VisualizerMode::Wave);
        full->backButton()->click();
        QVERIFY(!w.screens().isFullScreen());
        QCOMPARE(w.page().visualizerChoice()->current(), 1);
        w.faultless();
    }

    // Tab goes through the equalizer as it reads: the ready-made sound, the switch, the ten
    // bands from the lowest, the loudness switch, Reset, Close.
    void equalizerTabsAsItReads()
    {
        Window w;
        w.tools.setEqualizerOn(true);
        w.window.playingBar()->equalizerButton()->click();
        QCoreApplication::processEvents();
        player::EqualizerPanel* panel = w.screens().equalizer();
        QVERIFY(panel != nullptr && panel->isVisible());
        QList<QWidget*> expected{panel->presets(), panel->onSwitch()};
        for (int i = 0; i < model::kBandCount; ++i) {
            expected << panel->band(i);
        }
        expected << panel->loudnessSwitch() << panel->resetButton();
        QList<QWidget*> seen{expected.constFirst()};
        for (QWidget* at = expected.constFirst()->nextInFocusChain(); at != expected.constFirst() && seen.size() < 40;
             at = at->nextInFocusChain()) {
            if (at->focusPolicy() & Qt::TabFocus && at->isVisibleTo(panel) && at->isEnabled()) {
                seen << at;
            }
        }
        QStringList names;
        for (QWidget* each : std::as_const(seen)) {
            names << (each->accessibleName().isEmpty() ? each->objectName() : each->accessibleName());
        }
        QVERIFY2(seen.mid(0, expected.size()) == expected, qPrintable(names.join(u", ")));
    }

    void equalizerActsAtOnce()
    {
        Window w;
        QToolButton* button = w.window.playingBar()->equalizerButton();
        button->click();
        QCoreApplication::processEvents();
        player::EqualizerPanel* panel = w.screens().equalizer();
        QVERIFY(panel != nullptr && panel->isVisible());
        QVERIFY(button->isDown());
        // Off, it sounds flat and says so.
        QCOMPARE(panel->presets()->currentText(), u"Flat"_s);
        QVERIFY(!panel->presets()->isEnabled());

        w.tools.setEqualizerOn(true);
        QCoreApplication::processEvents();
        QCOMPARE(panel->presets()->currentText(), u"Jazz"_s);
        QVERIFY(w.data.player()->state().equalizerOn);
        QVERIFY(panel->band(0)->isEnabled());
        QCOMPARE(panel->band(1)->value(), 4);

        // A band moved by hand: the preset says Custom.
        panel->band(1)->setValue(-5);
        QCOMPARE(w.tools.equalizer().bands.at(1), -5);
        QVERIFY(w.tools.equalizer().preset.isEmpty());
        QCOMPARE(panel->presets()->currentIndex(), -1);

        panel->presets()->setCurrentIndex(panel->presets()->findText(u"Flat"_s));
        Q_EMIT panel->presets()->activated(panel->presets()->currentIndex());
        QCOMPARE(w.tools.equalizer().preset, u"Flat"_s);
        QCOMPARE(panel->band(1)->value(), 0);

        panel->resetButton()->click();
        QCOMPARE(w.tools.equalizer().bands, (std::array<int, model::kBandCount>{}));

        // Off: the bar and the bands say so; the bands show flat.
        panel->onSwitch()->click();
        QCoreApplication::processEvents();
        QVERIFY(!w.tools.equalizer().on);
        QVERIFY(!w.data.player()->state().equalizerOn);
        QVERIFY(!panel->band(0)->isEnabled());

        panel->loudnessSwitch()->click();
        QVERIFY(!w.tools.equalizer().sameLoudness);

        QTest::keyClick(panel, Qt::Key_Escape);
        QCoreApplication::processEvents();
        QVERIFY(w.screens().equalizer() == nullptr || !w.screens().equalizer()->isVisible());
        QVERIFY(!button->isDown());
    }

    void sleepTimer()
    {
        Window w;
        QMenu* menu = w.screens().openSleepMenu();
        QVERIFY(menu->isVisible());
        QVERIFY(actionNamed(menu, u"sleepOff"_s) == nullptr);
        QAction* thirty = actionNamed(menu, u"sleep30"_s);
        QVERIFY(thirty != nullptr && !thirty->isChecked());
        QCOMPARE(thirty->text(), u"30 minutes"_s);
        thirty->trigger();
        menu->close();
        QCoreApplication::processEvents();
        QCOMPARE(w.tools.sleepSecondsLeft(), 30 * 60);
        QCOMPARE(w.data.player()->state().sleepSecondsLeft, 30 * 60);
        QVERIFY(w.window.playingBar()->sleepButton()->text().contains(u"30:00"_s));

        // Open again: the time chosen is ticked, and it can be turned off.
        menu = w.screens().openSleepMenu();
        QVERIFY(actionNamed(menu, u"sleep30"_s)->isChecked());
        QAction* off = actionNamed(menu, u"sleepOff"_s);
        QVERIFY(off != nullptr);
        QCOMPARE(off->text(), u"Turn the timer off"_s);
        off->trigger();
        menu->close();
        QCoreApplication::processEvents();
        QCOMPARE(w.tools.sleepSecondsLeft(), -1);
        QCOMPARE(w.data.player()->state().sleepSecondsLeft, -1);

        // Another time.
        player::SleepTimeSheet* sheet = w.screens().openSleepTime();
        sheet->minutes()->setValue(25);
        sheet->primaryButton()->click();
        QCoreApplication::processEvents();
        QCOMPARE(w.tools.sleepSecondsLeft(), 25 * 60);
        QCOMPARE(w.tools.sleepMinutes(), 25);
    }

    void sleepTimerStopsThePlayer()
    {
        tk::ui::setAnimationsOff(false);
        Window w;
        w.tools.startSleep(1);
        w.tools.setSleepSecondsLeft(1);
        QTRY_COMPARE(w.tools.sleepSecondsLeft(), -1);
        QCOMPARE(w.data.player()->state().phase, model::PlayingState::Phase::Stopped);
    }

    void alarmSetChangedAndOff()
    {
        Window w;
        player::AlarmSheet* sheet = w.screens().openAlarm();
        QCOMPARE(sheet->primaryButton()->text(), u"Set alarm"_s);
        QVERIFY(sheet->turnOff() == nullptr);
        QCOMPARE(sheet->hour()->text(), u"06"_s);
        QCOMPARE(sheet->station()->currentText(), u"Sunrise Bhakti"_s);
        sheet->hour()->setValue(7);
        sheet->minute()->setValue(5);
        sheet->primaryButton()->click();
        QCoreApplication::processEvents();
        const model::AlarmState alarm = w.tools.alarm();
        QVERIFY(alarm.enabled);
        QCOMPARE(alarm.time, QTime(7, 5));
        QCOMPARE(alarm.days, quint8(0x1F));
        QCOMPARE(alarm.station.name, u"Sunrise Bhakti"_s);
        QVERIFY(w.toasts().contains(u"Alarm set: Sunrise Bhakti at 07:05 on weekdays."_s));
        QVERIFY(w.tools.nextAlarm().isValid());

        // The main menu says it.
        QMenu* menu = w.window.openMainMenu();
        QCOMPARE(menuAction(menu, u"alarm"_s)->text(), u"Alarm 07:05, weekdays"_s);
        menu->close();

        // Changing: Save and Turn off.
        sheet = w.screens().openAlarm();
        QCOMPARE(sheet->primaryButton()->text(), u"Save"_s);
        QVERIFY(sheet->turnOff() != nullptr);
        QCOMPARE(sheet->hour()->text(), u"07"_s);
        // No day: it cannot be set.
        sheet->days()->setDays(0);
        QVERIFY(!sheet->primaryButton()->isEnabled());
        sheet->days()->setDays(0x60);
        QVERIFY(sheet->primaryButton()->isEnabled());
        sheet->turnOff()->click();
        QCoreApplication::processEvents();
        QVERIFY(!w.tools.alarm().enabled);
        QVERIFY(!w.tools.nextAlarm().isValid());
    }

    void aMissedAlarmIsShown()
    {
        Window w;
        QCOMPARE(player::alarmMissedText(QDateTime(QDate(2026, 12, 21), QTime(6, 30))),
                 u"The 06:30 alarm did not ring: the computer was asleep."_s);
        Q_EMIT w.tools.alarmMissed(QDateTime(QDate(2026, 12, 21), QTime(6, 30)));
        QCoreApplication::processEvents();
        QVERIFY2(w.toasts().contains(u"The 06:30 alarm did not ring: the computer was asleep."_s),
                 qPrintable(w.toasts().join(u", ")));
    }

    void wakeWithThisStation()
    {
        Window w;
        player::AlarmSheet* sheet = w.screens().openAlarm(model::FakeData::station(u"gold"_s));
        QCOMPARE(sheet->station()->currentText(), u"Bollywood Gold"_s);
        QCOMPARE(sheet->chosen().station.id, model::FakeData::station(u"gold"_s).id);
        sheet->finish(false);
    }

    void smallPlayerStandsInForTheWindow()
    {
        Window w;
        Q_EMIT w.window.playingBar()->smallPlayerRequested();
        QCoreApplication::processEvents();
        player::SmallPlayer* small = w.screens().smallPlayer();
        QVERIFY(small != nullptr && small->isVisible());
        QVERIFY(!w.window.isVisible());
        QVERIFY(small->windowFlags().testFlag(Qt::WindowStaysOnTopHint));
        QCOMPARE(small->subLine()->text(), u"Camille Darcy Trio - Blue Hour in Lyon"_s);

        // It plays and stops the one player.
        small->playButton()->click();
        QCoreApplication::processEvents();
        QCOMPARE(w.data.player()->state().phase, model::PlayingState::Phase::Stopped);
        w.data.apply(u"bar:connecting"_s);
        QCoreApplication::processEvents();
        QCOMPARE(small->subLine()->text(), u"Connecting..."_s);
        w.faultless(small);

        // While recording: the time and Stop recording (owner, 2026-12-19), and the window grows for them.
        QVERIFY(!small->stopRecordingButton()->isVisible());
        const int narrow = small->width();
        w.data.apply(u"bar:recording"_s);
        QCoreApplication::processEvents();
        QVERIFY(small->stopRecordingButton()->isVisible());
        QVERIFY(small->recordingMark()->isVisible());
        QVERIFY(small->width() > narrow);
        w.faultless(small);
        small->stopRecordingButton()->click();
        QCoreApplication::processEvents();
        QVERIFY(!w.data.player()->state().recording);
        QVERIFY(!small->stopRecordingButton()->isVisible());

        small->backButton()->click();
        QCoreApplication::processEvents();
        QVERIFY(!small->isVisible());
        QVERIFY(w.window.isVisible());

        // Closing it returns too.
        w.screens().openSmallPlayer();
        small->close();
        QCoreApplication::processEvents();
        QVERIFY(w.window.isVisible());
    }

    void navigatingNeverTouchesTheSound()
    {
        // Owner's report: switching the visualizer, choosing Off, leaving full screen and the
        // small player all stopped the sound. Nothing the listener does to look around may.
        Window w;
        const model::PlayingState before = w.data.player()->state();
        QCOMPARE(before.phase, model::PlayingState::Phase::Playing);
        QSignalSpy sound(w.data.player(), &model::Player::stateChanged);
        const auto settle = [] { QCoreApplication::processEvents(); };
        w.openNowPlaying();
        for (const model::VisualizerMode mode : {model::VisualizerMode::Wave, model::VisualizerMode::Off,
                                                 model::VisualizerMode::Bars, model::VisualizerMode::Off,
                                                 model::VisualizerMode::Bars}) {
            w.tools.setVisualizerMode(mode);
            settle();
        }
        QTest::keyClick(&w.window, Qt::Key_F11);
        settle();
        QTest::keyClick(w.screens().fullScreen(), Qt::Key_Escape);
        settle();
        w.window.showMinimized();
        settle();
        w.window.showNormal();
        settle();
        w.window.openPlace(MainWindow::Home);
        settle();
        w.openNowPlaying();
        w.screens().openSmallPlayer();
        settle();
        w.screens().smallPlayer()->backButton()->click();
        settle();
        w.screens().openSmallPlayer();
        settle();
        w.screens().smallPlayer()->close();
        settle();
        QCOMPARE(sound.count(), 0);
        QCOMPARE(w.data.player()->state().phase, model::PlayingState::Phase::Playing);
        QCOMPARE(w.data.player()->state().station.id, before.station.id);
    }

    void barPictureOpensNowPlaying()
    {
        Window w;
        auto* art = w.window.playingBar()->findChild<StationArt*>();
        QVERIFY(art != nullptr);
        QTest::mouseClick(art, Qt::LeftButton);
        QCoreApplication::processEvents();
        QCOMPARE(w.window.currentPlace(), int(MainWindow::NowPlaying));
    }

    void mockLevelsLookLikeTheMock()
    {
        const QList<float> levels = model::FakePlayerTools::mockLevels(64);
        QCOMPARE(levels.size(), 64);
        for (const float level : levels) {
            QVERIFY(level > 0.0F && level <= 1.0F);
        }
        QCOMPARE(model::FakePlayerTools::mockLevels(64), levels);
    }

    void mirrorCostsAboutWhatBarsCost()
    {
        // The owner asked that the Mirror look cost no more than the bars. Checked on the full
        // screen's size, painted as the screen would, a frame at a time, by what the view asks
        // of the painter, which no load on the computer changes.
        Window w;
        model::FakePlayerTools& tools = w.tools;
        player::VisualizerFeed feed(tools);
        player::VisualizerView view(feed, 120);
        // An odd height, as windows have: the middle is then off the pixel grid.
        view.resize(1280, 561);
        const auto frame = [&view](int n, QPaintDevice* target) {
            // The same sound for both.
            view.showLevels(model::FakePlayerTools::mockLevels(64, static_cast<quint32>(n)));
            view.render(target);
        };

        // The painter's work: the Mirror lays its columns on in one picture, never a painter
        // call a column (1280 at this width; such a slip cost 1.0 ms a frame against 0.65).
        const auto countOf = [&](VisualizerMode mode) {
            tools.setVisualizerMode(mode);
            CountingDevice device(view.size());
            for (int n = 1; n <= 10; ++n) {
                frame(n, &device);
            }
            return std::array<int, 3>{device.engine.pictures / 10, device.engine.lines / 10, device.engine.shapes / 10};
        };
        const std::array<int, 3> barCount = countOf(VisualizerMode::Bars);
        const std::array<int, 3> mirrorCount = countOf(VisualizerMode::Mirror);
        const int barCalls = barCount[0] + barCount[1] + barCount[2];
        const int mirrorCalls = mirrorCount[0] + mirrorCount[1] + mirrorCount[2];
        qInfo() << "painter calls a frame (pictures, lines, shapes): bars" << barCount << "mirror" << mirrorCount;
        QCOMPARE(mirrorCount[1], 0);
        QVERIFY2(mirrorCount[2] <= 2, "the Mirror draws shapes one by one");
        QVERIFY(barCalls > 0);
        QVERIFY2(mirrorCalls > 0 && mirrorCalls <= 1280 / 40 + 4, qPrintable(QString::number(mirrorCalls)));

        // The processor's work, for a slip into working out pixels by hand each frame. Timed
        // only when asked (RADIOBOX_TIMING=1, on a quiet computer): even this thread's own
        // processor time swings by half under load, so in the ordinary run it is only shown.
        QImage target(view.size(), QImage::Format_ARGB32_Premultiplied);
        const auto turn = [&](VisualizerMode mode) {
            tools.setVisualizerMode(mode);
            const qint64 from = threadNanoseconds();
            for (int n = 1; n <= 30; ++n) {
                target.fill(Qt::transparent);
                frame(n, &target);
            }
            return threadNanoseconds() - from;
        };
        qint64 bars = std::numeric_limits<qint64>::max();
        qint64 mirror = std::numeric_limits<qint64>::max();
        for (int round = 0; round < 7; ++round) {
            bars = std::min(bars, turn(VisualizerMode::Bars));
            mirror = std::min(mirror, turn(VisualizerMode::Mirror));
        }
        const double barsMs = static_cast<double>(bars) / 30.0 / 1e6;
        const double mirrorMs = static_cast<double>(mirror) / 30.0 / 1e6;
        qInfo().nospace() << "a frame at 1280 by 561, the view's whole paint: bars " << barsMs << " ms, mirror "
                          << mirrorMs << " ms of processor time";
        // Measured 2026-12-19 on a quiet computer: bars 0.43 to 0.47 ms, mirror 0.62 to 0.69 ms.
        if (qEnvironmentVariableIntValue("RADIOBOX_TIMING") == 1) {
            QVERIFY2(mirrorMs <= barsMs * 1.7, qPrintable(u"%1 vs %2"_s.arg(mirrorMs).arg(barsMs)));
        }
    }

    void mirrorHasMirroredColumnsAboutABand()
    {
        Window w;
        w.openNowPlaying();
        w.page().visualizerChoice()->setCurrent(2);
        QCoreApplication::processEvents();
        QCOMPARE(w.tools.visualizerMode(), VisualizerMode::Mirror);
        player::VisualizerView* view = w.page().visualizer();
        QVERIFY(view->isVisible());
        QVERIFY(w.tools.isVisualizerRunning());
        // As the player sends it: the spectrum's 512 columns with their colours.
        QCOMPARE(view->levels().size(), 512);
        const QImage picture = view->grab().toImage();
        const int half = static_cast<int>(std::lround(picture.height() * player::MirrorLook::kHalfShare));
        const int band = picture.height() - (2 * half);
        const QColor ground = picture.pixelColor(picture.width() - 1, 0);
        const auto lit = [&](int x, int y) { return picture.pixelColor(x, y) != ground; };
        const auto reachUp = [&](int x) {
            int d = 0;
            while (d < half && lit(x, half - 1 - d)) {
                ++d;
            }
            return d;
        };
        const auto reachDown = [&](int x) {
            int d = 0;
            while (d < half && lit(x, half + band + d)) {
                ++d;
            }
            return d;
        };
        // A band of full colour across the middle, the same in each of its rows.
        QVERIFY(band >= 2);
        int columns = 0;
        int tallest = 0;
        int tallestAt = 0;
        for (int x = 0; x < picture.width(); ++x) {
            QCOMPARE(picture.pixelColor(x, half + band - 1), picture.pixelColor(x, half));
            // Mirrored: as far down as up.
            const int up = reachUp(x);
            QVERIFY2(std::abs(up - reachDown(x)) <= 1, qPrintable(u"%1 vs %2 at %3"_s.arg(up).arg(reachDown(x)).arg(x)));
            columns += up > 0 ? 1 : 0;
            if (up > tallest) {
                tallest = up;
                tallestAt = x;
            }
        }
        // One column a pixel, each its own height: the outline is not a few lumps.
        QVERIFY2(columns > picture.width() / 2, qPrintable(QString::number(columns)));
        // Brightest at the band, fading to its tip.
        const auto strength = [&](int x, int y) {
            const QColor c = picture.pixelColor(x, y);
            return std::abs(c.lightness() - ground.lightness());
        };
        QVERIFY2(tallest > 6, qPrintable(QString::number(tallest)));
        QVERIFY(strength(tallestAt, half - 1) > strength(tallestAt, half - tallest + 1));
        // Taller at the low notes than the high ones.
        const auto tallestIn = [&](int from, int to) {
            int most = 0;
            for (int x = from; x < to; ++x) {
                most = std::max(most, reachUp(x));
            }
            return most;
        };
        QVERIFY(tallestIn(0, picture.width() / 3) > tallestIn(picture.width() * 2 / 3, picture.width()));
        // The stereo shows as colour: somewhere gold (more red than blue), somewhere blue.
        bool gold = false;
        bool blue = false;
        for (int x = 0; x < picture.width(); ++x) {
            const QColor c = picture.pixelColor(x, half);
            gold = gold || c.red() > c.blue() + 30;
            blue = blue || c.blue() > c.red() + 30;
        }
        QVERIFY(gold && blue);
        w.faultless(&w.window);

        // Kept like the other looks, in the full screen too.
        w.screens().openFullScreen(false);
        QCoreApplication::processEvents();
        QCOMPARE(w.screens().fullScreen()->choice()->current(), 2);
    }

    void glowHasColouredBarsAndGlowingTips()
    {
        Window w;
        w.openNowPlaying();
        w.page().visualizerChoice()->setCurrent(3);
        QCoreApplication::processEvents();
        QCOMPARE(w.tools.visualizerMode(), VisualizerMode::Glow);
        player::VisualizerView* view = w.page().visualizer();
        // The bars follow the sound smoothly: give them time to get there.
        QElapsedTimer settling;
        settling.start();
        while (settling.elapsed() < 1500) {
            view->repaint();
            QTest::qWait(16);
        }
        const QImage picture = view->grab().toImage();
        const QColor ground = picture.pixelColor(picture.width() - 1, 0);
        // Colours of the rainbow from left to right: the low notes' hue is not the high ones'.
        const auto hueNear = [&](int from, int to) {
            for (int x = from; x < to; ++x) {
                for (int y = picture.height() - 1; y >= 0; --y) {
                    const QColor c = picture.pixelColor(x, y);
                    if (c.hsvSaturation() > 80 && c.value() > 60) {
                        return c.hsvHue();
                    }
                }
            }
            return -1;
        };
        const int low = hueNear(0, picture.width() / 6);
        const int middle = hueNear(picture.width() * 2 / 5, picture.width() * 3 / 5);
        qInfo() << "hues: low notes" << low << "middle" << middle;
        QVERIFY(low >= 0 && middle >= 0);
        QVERIFY(std::abs(low - middle) > 40);
        // The bars are thin lines a third of their cell wide, with a light round each tip that
        // the short view keeps small (owner, 2026-12-19: in a window the lights ran into each
        // other in one band): across the low and middle notes a row near the foot shows the
        // bars with dark gaps between them.
        const int row = picture.height() * 3 / 4;
        int glowing = 0;
        for (int x = 0; x < picture.width() / 2; ++x) {
            glowing += picture.pixelColor(x, row) != ground ? 1 : 0;
        }
        const QByteArray lit = u"%1 of %2"_s.arg(glowing).arg(picture.width() / 2).toUtf8();
        QVERIFY2(glowing > picture.width() / 10, lit.constData());
        QVERIFY2(glowing < picture.width() * 2 / 5, lit.constData());
        w.faultless(&w.window);
    }

    // The Ring look (owner, 2026-12-20): marks round a circle in the middle of the view, the
    // middle itself empty, nothing in the corners.
    void ringIsRoundWithAnEmptyMiddle()
    {
        Window w;
        w.openNowPlaying();
        w.window.resize(1280, 1100);
        w.page().visualizerChoice()->setCurrent(4);
        QCoreApplication::processEvents();
        QCOMPARE(w.tools.visualizerMode(), VisualizerMode::Ring);
        player::VisualizerView* view = w.page().visualizer();
        QElapsedTimer settling;
        settling.start();
        while (settling.elapsed() < 500) {
            view->repaint();
            QTest::qWait(16);
        }
        const QImage picture = view->grab().toImage();
        const QColor ground = picture.pixelColor(0, 0);
        const QPoint centre = picture.rect().center();
        const int side = std::min(picture.width(), picture.height());
        const auto litAround = [&](double share) {
            int lit = 0;
            for (int k = 0; k < 360; k += 5) {
                const double a = k * std::numbers::pi / 180;
                const QPoint at = centre + QPoint(qRound(std::cos(a) * share * side / 2), qRound(std::sin(a) * share * side / 2));
                lit += picture.pixelColor(at) != ground ? 1 : 0;
            }
            return lit;
        };
        // The marks' circle is lit nearly all round; the middle is not. A small ring's circle is
        // larger in its box.
        const int ring = std::max({litAround(0.56), litAround(0.57), litAround(0.58), litAround(0.69),
                                   litAround(0.7), litAround(0.71)});
        QVERIFY2(ring > 40, qPrintable(QString::number(ring)));
        QCOMPARE(picture.pixelColor(centre), ground);
        QCOMPARE(picture.pixelColor(picture.width() - 1, picture.height() - 1), ground);
        w.faultless(&w.window);
    }

    // Owner, 2026-12-20: in a window the ring was small and crowded. Behind the page it rises
    // higher than the bars do, and still takes no room: the song and the earlier songs stay as
    // they are (design Backdrop, 2026-12-21).
    void ringTakesTheRoomInAWindow()
    {
        Window w;
        w.openNowPlaying();
        w.window.resize(1440, 1000);
        QCoreApplication::processEvents();
        w.tools.setVisualizerMode(VisualizerMode::Bars);
        QCoreApplication::processEvents();
        auto* song = w.page().findChild<QWidget*>(u"nowMain"_s);
        QVERIFY(song != nullptr);
        const QRect songAt(song->mapTo(&w.window, QPoint()), song->size());
        const int barsHigh = w.page().visualizer()->height();
        const int barsEarlier = w.page().earlierCount();
        w.tools.setVisualizerMode(VisualizerMode::Ring);
        QCoreApplication::processEvents();
        const int ringHigh = w.page().visualizer()->height();
        qInfo() << "visualizer height: bars" << barsHigh << "ring" << ringHigh;
        QVERIFY2(ringHigh > barsHigh * 11 / 10, qPrintable(u"%1 against %2"_s.arg(ringHigh).arg(barsHigh)));
        QCOMPARE(w.page().earlierCount(), barsEarlier);
        QCOMPARE(QRect(song->mapTo(&w.window, QPoint()), song->size()), songAt);
        w.faultless(&w.window);
    }

    // The Lights look (owner, 2026-12-20): columns of round lights, lit from the bottom, green
    // there, red at the top, the unlit ones dark but there.
    // Owner, 2026-12-20: the Mirror's loud columns ran to the picture's edges, cut flat there.
    void mirrorStaysInsideItsPicture()
    {
        player::MirrorLook look;
        QImage picture(400, 200, QImage::Format_ARGB32_Premultiplied);
        for (const float loudness : {1.0F, 3.0F}) {
            picture.fill(Qt::transparent);
            player::VisualizerFrame frame;
            frame.levels = QList<float>(64, loudness);
            frame.colours = QList<QRgb>(64, qRgb(255, 160, 40));
            {
                QPainter p(&picture);
                look.paint(p, picture.rect(), frame, 0.016);
            }
            int topLit = 0;
            int middleLit = 0;
            const int edge = picture.height() / 20;
            for (int x = 40; x < 360; ++x) {
                for (int y = 0; y < edge; ++y) {
                    topLit += qAlpha(picture.pixel(x, y)) > 0 ? 1 : 0;
                    topLit += qAlpha(picture.pixel(x, picture.height() - 1 - y)) > 0 ? 1 : 0;
                }
                middleLit += qAlpha(picture.pixel(x, picture.height() / 2)) > 0 ? 1 : 0;
            }
            QCOMPARE(topLit, 0);
            QCOMPARE(middleLit, 320);
        }
    }

    // The looks drawn as bars move alike, and nothing of them runs out of the box, at the
    // loudest either (owner, 2026-12-21: Bars jumped far more than Glow; keep them inside).
    void barLooksMoveAlikeAndStayInTheirBox()
    {
        // One motion: a sudden loud note is met within a few frames, not in one, and a tall
        // (full screen) box moves a little gentler than a short one.
        QVERIFY(player::BarHeights::riseTime(900) > player::BarHeights::riseTime(200));
        QVERIFY(player::BarHeights::fallTime(900) > player::BarHeights::fallTime(200));
        QVERIFY(player::BarHeights::riseTime(200) < player::BarHeights::fallTime(200));
        player::BarHeights heights;
        const QList<float> loud(8, 1.0F);
        heights.listen(loud, 0.016);
        QList<float> targets;
        for (const float level : loud) {
            targets << heights.measured(level);
        }
        heights.move(targets, 0.016, 200);
        QVERIFY2(heights.at(0) > 0.2F && heights.at(0) < 0.6F, qPrintable(QString::number(static_cast<double>(heights.at(0)))));
        for (int i = 0; i < 20; ++i) {
            heights.move(targets, 0.016, 200);
        }
        QVERIFY(qAbs(heights.at(0) - player::BarHeights::kHeadroom) < 0.01F);

        // Painted on a larger clear picture, the loudest sound, steady and beating, leaves no ink
        // outside the box, in a short box and a tall one.
        for (const QSize box : {QSize(360, 120), QSize(900, 600)}) {
            player::BarsLook bars;
            player::GlowLook glow;
            player::RingLook ring;
            player::LightsLook lights;
            player::FadeLook fade;
            const std::array<std::pair<const char*, player::VisualizerLook*>, 5> looks{
                {{"Bars", &bars}, {"Glow", &glow}, {"Ring", &ring}, {"Lights", &lights}, {"Fade", &fade}}};
            for (const auto& [name, look] : looks) {
                look->setBars(48);
                QImage picture(box + QSize(80, 80), QImage::Format_ARGB32_Premultiplied);
                const QRect inside(QPoint(40, 40), box);
                for (int step = 0; step < 60; ++step) {
                    player::VisualizerFrame frame;
                    const float level = step % 10 < 5 ? 1.0F : 0.6F;
                    frame.levels = QList<float>(256 + model::kRingWaveColumns, level);
                    picture.fill(Qt::transparent);
                    QPainter p(&picture);
                    look->paint(p, inside, frame, 0.016);
                }
                int outside = 0;
                for (int y = 0; y < picture.height(); ++y) {
                    for (int x = 0; x < picture.width(); ++x) {
                        outside += !inside.contains(x, y) && qAlpha(picture.pixel(x, y)) > 8 ? 1 : 0;
                    }
                }
                QVERIFY2(outside == 0, qPrintable(u"%1 in %2x%3: %4 pixels outside the box"_s.arg(QString::fromLatin1(name)).arg(box.width()).arg(box.height()).arg(outside)));
            }
        }
    }

    void lightsStandInColumnsGreenToRed()
    {
        Window w;
        w.openNowPlaying();
        w.window.resize(1280, 1000);
        w.page().visualizerChoice()->setCurrent(5);
        QCoreApplication::processEvents();
        QCOMPARE(w.tools.visualizerMode(), VisualizerMode::Lights);
        player::VisualizerView* view = w.page().visualizer();
        QElapsedTimer settling;
        settling.start();
        while (settling.elapsed() < 500) {
            view->repaint();
            QTest::qWait(16);
        }
        const QImage picture = view->grab().toImage().convertToFormat(QImage::Format_RGB32);
        const qreal ratio = picture.devicePixelRatio();
        const QRect room = player::LightsLook::roomFor(view->rect());
        const int rows = player::LightsLook::rowsFor(room.size());
        const double across = static_cast<double>(room.width()) / player::LightsLook::kColumns;
        const double high = std::min(across, static_cast<double>(room.height()) / rows);
        const auto lamp = [&](int column, int row) {
            const QPointF at(room.left() + ((column + 0.5) * across), room.top() + room.height() - ((row + 0.5) * high));
            return picture.pixelColor((at * ratio).toPoint());
        };
        int greenLit = 0;
        int redDark = 0;
        for (int column = 0; column < player::LightsLook::kColumns; ++column) {
            const QColor foot = lamp(column, 0);
            greenLit += foot.hsvHue() > 90 && foot.hsvHue() < 160 && foot.value() > 150 ? 1 : 0;
            const QColor top = lamp(column, rows - 1);
            redDark += (top.hsvHue() > 320 || top.hsvHue() < 20) && top.value() < 110 ? 1 : 0;
        }
        qInfo() << rows << "rows; lit green at the foot" << greenLit << "dark red at the top" << redDark;
        QVERIFY(rows >= player::LightsLook::kLeastRows);
        QVERIFY(greenLit > player::LightsLook::kColumns / 2);
        QVERIFY(redDark > player::LightsLook::kColumns / 2);
        // Between two lamps of the foot row, the ground.
        const QPointF between(room.left() + across, room.top() + room.height() - (high / 2));
        // Nothing lit at the very edge of the view: the lamps' glow stays inside it.
        const QColor edge = picture.pixelColor(picture.width() - 1, picture.height() - 1);
        QVERIFY2(edge.value() < 60, qPrintable(edge.name()));
        QVERIFY(picture.pixelColor((between * ratio).toPoint()).value() < lamp(1, 0).value());
        w.faultless(&w.window);
    }

    // The Fade look (owner, 2026-12-20): wide bars in the accent colour, solid at the foot and
    // fading to nothing at the top, following the accent chosen in Settings.
    void fadeBarsFadeUpInTheAccent()
    {
        {
            Window w;
            w.openNowPlaying();
            w.page().visualizerChoice()->setCurrent(6);
            QCoreApplication::processEvents();
            QCOMPARE(w.tools.visualizerMode(), VisualizerMode::Fade);
            w.faultless(&w.window);
        }
        // Painted on a clear picture: the bars' foot, a little above the bottom, and where a bar
        // meets the clear at its top it has no hard edge (no step of more than a fifth of full
        // strength from one pixel to the next going up).
        const auto check = [](const QColor& accent) {
            player::FadeLook look;
            look.setBars(48);
            QImage picture(960, 300, QImage::Format_ARGB32_Premultiplied);
            player::VisualizerFrame frame;
            for (int i = 0; i < 256; ++i) {
                frame.levels << static_cast<float>(0.25 + (0.7 * std::abs(std::sin(i * 0.11))));
            }
            for (int step = 0; step < 30; ++step) {
                picture.fill(Qt::transparent);
                QPainter p(&picture);
                look.paint(p, picture.rect(), frame, 0.016);
            }
            const QImage straight = picture.convertToFormat(QImage::Format_ARGB32);
            int columns = 0;
            int accented = 0;
            int hardEdges = 0;
            int litTop = 0;
            for (int x = 3; x < straight.width(); x += 20) {
                const QColor foot = straight.pixelColor(x, straight.height() - 4);
                if (foot.alpha() < 100) {
                    continue; // a gap between two bars
                }
                ++columns;
                accented += std::abs(foot.hsvHue() - accent.hsvHue()) < 20 ? 1 : 0;
                for (int y = straight.height() - 4; y > 0; --y) {
                    if (straight.pixelColor(x, y).alpha() - straight.pixelColor(x, y - 1).alpha() > 255 / 5) {
                        ++hardEdges;
                        break;
                    }
                }
                litTop += straight.pixelColor(x, 0).alpha() > 40 ? 1 : 0;
            }
            qInfo() << columns << "bars looked at," << accented << "in" << accent.name() << "," << hardEdges
                    << "hard tops," << litTop << "lit at the very top";
            QVERIFY(columns > 30);
            QVERIFY(accented > columns * 3 / 4);
            QCOMPARE(hardEdges, 0);
            QCOMPARE(litTop, 0);
        };
        check(tk::ui::tokens().accent);
        radiobox::ui::setAccent(u"blue"_s);
        check(tk::ui::tokens().accent);
        radiobox::ui::setAccent(u"robin"_s);
    }

    void motionMovesBetweenFrames()
    {
        // Frames come 33 ms apart; between them the numbers move in a straight line, and a
        // new frame starts from where they stood.
        player::VisualizerMotion motion;
        constexpr qint64 kMs = 1'000'000;
        motion.push({0.0F, 1.0F}, {}, 0);
        motion.push({1.0F, 0.0F}, {}, 33 * kMs);
        motion.push({0.0F, 1.0F}, {}, 66 * kMs);
        QVERIFY(motion.interval() > 17 * kMs && motion.interval() < 33 * kMs);
        const qint64 step = motion.interval();
        const QList<float> start = motion.at(66 * kMs).levels;
        const QList<float> halfway = motion.at((66 * kMs) + (step / 2)).levels;
        const QList<float> there = motion.at((66 * kMs) + step).levels;
        QCOMPARE(there, (QList<float>{0.0F, 1.0F}));
        QVERIFY(std::abs(halfway.at(0) - ((start.at(0) + 0.0F) / 2)) < 0.02F);
        QVERIFY(std::abs(halfway.at(1) - ((start.at(1) + 1.0F) / 2)) < 0.02F);
        QVERIFY(motion.isMoving((66 * kMs) + (step / 2)));
        QVERIFY(!motion.isMoving((66 * kMs) + step));
    }

    void paintsAtTheScreensRateBetweenFrames()
    {
        // The player sends 30 frames a second; the view paints about twice as often, moving
        // between them, and stops when they stop or it is hidden. Counted, not timed to the
        // millisecond, so a loaded computer does not decide.
        Window w;
        w.openNowPlaying();
        player::VisualizerView* view = w.page().visualizer();
        QVERIFY(view->isVisible());
        QVERIFY(view->paintRate() >= 60);
        int frames = 0;
        QTimer feed;
        feed.setTimerType(Qt::PreciseTimer);
        connect(&feed, &QTimer::timeout, this, [&] {
            ++frames;
            view->showLevels(model::FakePlayerTools::mockLevels(64, static_cast<quint32>(frames)));
        });
        feed.start(33);
        QTest::qWait(200);
        const int framesBefore = frames;
        const int paintsBefore = view->paints();
        QTest::qWait(1000);
        const int sent = frames - framesBefore;
        const int painted = view->paints() - paintsBefore;
        qInfo() << "in a second:" << sent << "frames," << painted << "paints";
        QVERIFY(view->isMoving());
        QVERIFY2(painted >= sent * 3 / 2, qPrintable(u"%1 paints for %2 frames"_s.arg(painted).arg(sent)));
        QVERIFY2(painted >= 45, qPrintable(QString::number(painted)));

        // No new frames: it settles and stops painting.
        feed.stop();
        QTRY_VERIFY_WITH_TIMEOUT(!view->isMoving(), 3000);
        int still = view->paints();
        QTest::qWait(300);
        QVERIFY2(view->paints() - still <= 1, qPrintable(QString::number(view->paints() - still)));

        // Hidden: frames that come start nothing.
        w.window.openPlace(MainWindow::Home);
        QCoreApplication::processEvents();
        still = view->paints();
        feed.start(33);
        QTest::qWait(300);
        feed.stop();
        QCOMPARE(view->paints(), still);
        QVERIFY(!view->isMoving());
    }
};

QTEST_MAIN(TstUiPlayer)
#include "tst_ui_player.moc"
