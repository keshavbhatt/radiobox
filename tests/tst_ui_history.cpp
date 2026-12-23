// History and Recordings: songs and stations grouped by day with when and how long, the search,
// clearing after a question, the empty states, the recording being made, and a recording
// deleted with a way back.

#include "tk/ui/overlays.h"
#include "tk/ui/style.h"
#include "tk/ui/testing.h"
#include "ui/look.h"
#include "ui/model/fake_data.h"
#include "ui/model/sources.h"
#include "ui/pages/history_page.h"
#include "ui/pages/recordings_page.h"
#include "ui/parts/rows.h"
#include "ui/parts/station_art.h"
#include "ui/parts/text_lines.h"
#include "ui/shell/main_window.h"

#include <QApplication>
#include <QImage>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobox::ui;

namespace {

struct Window
{
    model::FakeData data;
    MainWindow window{Sources{*data.catalogue(), *data.library(), *data.player(), data.recordings()}};

    Window()
    {
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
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

    void faultless()
    {
        QTest::qWait(20);
        const QStringList faults = tk::ui::testing::allFaults(&window);
        QVERIFY2(faults.isEmpty(), qPrintable(faults.join(u'\n')));
    }
};

model::StationPlay playOf(int startHour, int startMinute, int seconds)
{
    model::StationPlay play;
    play.startedAt = QDateTime(QDate(2026, 12, 19), QTime(startHour, startMinute));
    play.seconds = seconds;
    return play;
}

} // namespace

class TstUiHistory : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        // The tests' clock and words are India's in English, as main() makes them there, on
        // every system: Windows takes both from its own settings, not from LANG.
        QLocale::setDefault(QLocale(u"en_IN"_s));
        setClockLocale(QLocale(u"en_IN"_s));
        tk::ui::init(*qApp, lookConfig());
        tk::ui::setAnimationsOff(true);
        tk::ui::setTheme(tk::ui::Theme::Dark);
    }

    void wordsForWhenAndHowLong()
    {
        QCOMPARE(HistoryPage::playedText(playOf(21, 0, 15 * 60), false), u"9:00\u202fpm · 15 min"_s);
        QCOMPARE(HistoryPage::playedText(playOf(21, 30, 70 * 60), false), u"9:30\u202fpm · 1 h 10 min"_s);
        QCOMPARE(HistoryPage::playedText(playOf(18, 0, 120 * 60), false), u"6:00\u202fpm · 2 h"_s);
        QCOMPARE(HistoryPage::playedText(playOf(21, 15, 0), true), u"since 9:15\u202fpm"_s);
        const QDate today(2026, 12, 19);
        QCOMPARE(HistoryPage::dayText(today, today), u"Today"_s);
        QCOMPARE(HistoryPage::dayText(today.addDays(-1), today), u"Yesterday"_s);
        QVERIFY(!HistoryPage::dayText(today.addDays(-5), today).isEmpty());

        QCOMPARE(RecordingsPage::sizeText(7'400'000), u"7.4 MB"_s);
        QCOMPARE(RecordingsPage::sizeText(96'000'000), u"96 MB"_s);
        QCOMPARE(RecordingsPage::sizeText(512), u"512 B"_s);
        QCOMPARE(RecordingsPage::clockText(252), u"04:12"_s);
        model::Recording r;
        r.station.name = u"Jazz Cellar"_s;
        r.seconds = 308;
        r.finishedAt = QDateTime(today, QTime(21, 37));
        QCOMPARE(RecordingsPage::fileLine(r, today), u"Jazz Cellar · 5:08 · today 9:37\u202fpm"_s);
    }

    void songsAndStationsByDay()
    {
        Window w;
        // Tall enough for every song of the invented history to be a row in sight.
        w.window.resize(1280, 1500);
        w.window.openPlace(MainWindow::History);
        HistoryPage* page = w.window.historyPage();
        // Stations first (owner, 2026-12-20); a change of list is told, so it can be kept.
        QCOMPARE(page->view(), HistoryPage::View::Stations);
        QTRY_COMPARE(page->stationRows().size(), w.data.library()->stationHistory().size());
        QSignalSpy told(page, &HistoryPage::viewChanged);
        page->setView(HistoryPage::View::Songs);
        QCOMPARE(told.size(), 1);
        // The history is read without holding the window: it shows once the answer is in.
        QTRY_COMPARE(page->songRows().size(), w.data.library()->songHistory().size());
        w.faultless();

        // Export saves what is shown, and its window says so.
        QCOMPARE(page->exportSearch(), QString());
        QCOMPARE(page->exportTitle(), u"Export the song history"_s);
        page->searchBox()->setText(u"marea"_s);
        QTRY_COMPARE(page->songRows().size(), 2);
        QCOMPARE(page->exportSearch(), u"marea"_s);
        QCOMPARE(page->exportTitle(), u"Save the 2 songs shown"_s);
        QCOMPARE(w.data.library()->exportSongs(QString(), false, page->exportSearch()).count, 2);
        page->searchBox()->clear();
        QTRY_COMPARE(page->exportTitle(), u"Export the song history"_s);

        page->setView(HistoryPage::View::Stations);
        QTRY_COMPARE(page->stationRows().size(), w.data.library()->stationHistory().size());
        w.faultless();
    }

    // A song whose cover was found when it played shows it (owner, 2026-12-20: covers where
    // the made-up song picture stood).
    void songsShowTheirKeptCovers()
    {
        QTemporaryDir dir;
        const QString file = dir.filePath(u"cover.png"_s);
        QImage cover(500, 500, QImage::Format_RGB32);
        cover.fill(QColor(30, 180, 220));
        QVERIFY(cover.save(file));
        Window w;
        const model::Song first = w.data.library()->songHistory().constFirst().song;
        w.data.library()->setCoverFile(first, file);
        w.window.openPlace(MainWindow::History);
        HistoryPage* page = w.window.historyPage();
        page->setView(HistoryPage::View::Songs);
        QTRY_VERIFY(!page->songRows().isEmpty());
        int withCover = 0;
        for (const SongRow* row : page->songRows()) {
            const QImage drawn = row->art()->grab().toImage();
            const bool blue = drawn.pixelColor(drawn.width() / 2, drawn.height() / 2).rgb() == QColor(30, 180, 220).rgb();
            QCOMPARE(blue, row->song().line() == first.line());
            withCover += blue ? 1 : 0;
        }
        QVERIFY(withCover >= 1);
    }

    void clearingAsksFirst()
    {
        Window w;
        w.window.openPlace(MainWindow::History);
        HistoryPage* page = w.window.historyPage();
        page->setView(HistoryPage::View::Songs);
        Q_EMIT page->clearSongsRequested();
        QCoreApplication::processEvents();
        QVERIFY(!w.data.library()->songHistory().isEmpty());
        tk::ui::Sheet* ask = nullptr;
        for (tk::ui::Sheet* sheet : w.window.findChildren<tk::ui::Sheet*>()) {
            if (sheet->isOpen()) {
                ask = sheet;
            }
        }
        QVERIFY(ask != nullptr);
        ask->primaryButton()->click();
        QCoreApplication::processEvents();
        QVERIFY(w.data.library()->songHistory().isEmpty());
        QTRY_VERIFY(page->isEmpty());
        QVERIFY(!page->searchBox()->isVisible());
        w.faultless();
    }

    void recordingsWithTheOneBeingMade()
    {
        Window w;
        w.data.apply(u"bar:recording"_s);
        w.window.openPlace(MainWindow::Recordings);
        RecordingsPage* page = w.window.recordingsPage();
        QVERIFY(page->liveRow() != nullptr);
        QCOMPARE(page->liveRow()->accessibleName(), u"Camille Darcy Trio - Blue Hour in Lyon"_s);
        // The five songs and the one being made; whole recordings wait behind their choice.
        QCOMPARE(page->rows().size(), 6);
        w.faultless();
        page->setSongs(false);
        QCOMPARE(page->rows().size(), 1 + 13);
        page->setSongs(true);

        Q_EMIT page->stopRecordingRequested();
        QCoreApplication::processEvents();
        QVERIFY(page->liveRow() == nullptr);

        // Right after another station is chosen, the last song is listed while it is written,
        // with no Stop: nothing records any more.
        w.data.apply(u"bar:saving"_s);
        QCoreApplication::processEvents();
        QVERIFY(page->liveRow() != nullptr);
        QCOMPARE(page->liveRow()->accessibleName(), u"Camille Darcy Trio - Blue Hour in Lyon"_s);
        QVERIFY(page->liveRow()->findChild<QPushButton*>() == nullptr);
    }

    void deletingCanBeUndone()
    {
        Window w;
        w.window.openPlace(MainWindow::Recordings);
        const QList<model::Recording> before = w.data.recordings()->recordings();
        w.window.removeRecording(before.first().path);
        QCoreApplication::processEvents();
        QCOMPARE(w.data.recordings()->recordings().size(), before.size() - 1);
        QCOMPARE(w.toasts(), QStringList{u"Deleted Elias Brandt Quartet - Round the Corner.m4a."_s});
        auto* toast = w.window.findChild<tk::ui::Toast*>();
        QVERIFY(toast != nullptr && toast->actionButton() != nullptr);
        toast->actionButton()->click();
        QCoreApplication::processEvents();
        QCOMPARE(w.data.recordings()->recordings().size(), before.size());
    }

    void nothingRecordedYet()
    {
        Window w;
        w.data.apply(u"rec:empty"_s);
        w.window.openPlace(MainWindow::Recordings);
        QVERIFY(w.window.recordingsPage()->isEmpty());
        w.faultless();
    }
};

QTEST_MAIN(TstUiHistory)
#include "tst_ui_history.moc"
