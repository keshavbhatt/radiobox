// Words in any script, at any size and in either direction: a station's tile takes the first
// letter of its own script, right-to-left names are drawn in their own direction, counts read as
// English, and the window at its smallest with the largest text and names in many scripts cuts
// nothing without a tooltip and keeps every part inside its parent. A right-to-left window
// mirrors.

#include "tk/ui/style.h"
#include "tk/ui/testing.h"
#include "ui/look.h"
#include "ui/model/fake_data.h"
#include "ui/model/sources.h"
#include "ui/parts/station_art.h"
#include "ui/parts/text_lines.h"
#include "ui/shell/main_window.h"

#include <QApplication>
#include <QCoreApplication>
#include <QPainter>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobox::ui;

namespace {

struct Window
{
    model::FakeData data;
    MainWindow window{Sources{*data.catalogue(), *data.library(), *data.player()}};

    explicit Window(const QSize& size, Qt::LayoutDirection direction = Qt::LeftToRight)
    {
        window.setLayoutDirection(direction);
        window.resize(size);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QCoreApplication::processEvents();
    }
};

QString plural(const char* context, const char* text, int n)
{
    return QCoreApplication::translate(context, text, nullptr, n);
}

} // namespace

class TstUiText : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        // The demo's names in many scripts, long ones and a 300-character song title.
        qputenv("RADIOBOX_DEBUG_HARD_TEXT", "1");
        tk::ui::init(*qApp, lookConfig());
        tk::ui::setAnimationsOff(true);
    }

    // A title in a box tighter than its font keeps the tails of its g and y, and its accents
    // (owner, 2026-12-21: "This Light Between Us" lost the tail of its g): the line draws as much
    // ink as the same words on an open page, and stays the mocks' height when it can.
    void aTightLineKeepsItsInk()
    {
        // In every role and at many sizes of text, so each way the text's top rounds is met
        // (CI's fonts lost a row where these did not).
        const QFont before = QApplication::font();
        for (const QString& family : {before.family(), u"DejaVu Sans"_s, u"Liberation Sans"_s, u"Noto Sans"_s}) {
        QFont base = before;
        base.setFamily(family);
        QApplication::setFont(base);
        for (int step = 0; step <= 25; ++step) {
          tk::ui::setTextSize(1.0 + (step * 0.02));
          for (const tk::ui::Role role : {tk::ui::Role::Display, tk::ui::Role::Title, tk::ui::Role::Heading, tk::ui::Role::Body}) {
          for (const QString& words : {u"This Light Between Us"_s, u"\u00c9gypte, Jy\u00e4skyl\u00e4"_s}) {
            radiobox::ui::Line line(words, role, tk::ui::Tone::Text, 1.15);
            const QFont font = line.font();
            line.resize(line.sizeHint().width() + 20, line.sizeHint().height());
            const QImage drawn = line.grab().toImage();
            QImage open(drawn.width(), drawn.height() * 3, QImage::Format_ARGB32);
            const QColor ground = line.palette().color(line.backgroundRole());
            open.fill(ground);
            {
                QPainter painter(&open);
                painter.setFont(line.font());
                painter.setPen(line.palette().color(line.foregroundRole()));
                painter.drawText(QPointF(0, qRound(drawn.height() * 1.5)), words);
            }
            // The rows the words leave ink in: a cut tail or accent leaves fewer.
            const auto inkRows = [](const QImage& image, const QColor& paper) {
                int rows = 0;
                for (int y = 0; y < image.height(); ++y) {
                    bool any = false;
                    for (int x = 0; x < image.width() && !any; ++x) {
                        any = qAbs(image.pixelColor(x, y).lightness() - paper.lightness()) > 60;
                    }
                    rows += any ? 1 : 0;
                }
                return rows;
            };
            const int shown = inkRows(drawn, ground);
            const int whole = inkRows(open, ground);
            QVERIFY2(shown >= whole, qPrintable(u"%1 in %5 at %2 pt: %3 of %4 rows"_s.arg(words).arg(font.pointSizeF()).arg(shown).arg(whole).arg(font.family())));
          }
          }
        }
        }
        QApplication::setFont(before);
        tk::ui::setTextSize(1.0);
        radiobox::ui::Line plain(u"This Light Between Us"_s, tk::ui::Role::Title, tk::ui::Tone::Text, 1.15);
        QCOMPARE(plain.sizeHint().height(), radiobox::ui::lineBox(plain.font(), 1.15));
    }

    void initials_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("initials");
        QTest::newRow("two words") << u"Jazz Cellar"_s << u"JC"_s;
        QTest::newRow("quiet word") << u"Nordlys FM"_s << u"N"_s;
        QTest::newRow("apostrophe") << u"D'Angelo Radio"_s << u"D"_s;
        QTest::newRow("emoji first") << u"🎧 Indie Shelf 🎸🔥 Berlin"_s << u"IS"_s;
        QTest::newRow("marks kept") << u"Z̈éphyr Déép"_s << u"Z̈D"_s;
        QTest::newRow("Hindi with its vowel sign") << u"बॉलीवुड गोल्ड रेडियो"_s << u"बॉ"_s;
        QTest::newRow("Tamil before a number") << u"சூரியன் எஃப்எம் சென்னை 93.5"_s << u"சூ"_s;
        QTest::newRow("Hebrew before a number") << u"רדיו גלי ישראל 88"_s << u"ר"_s;
        QTest::newRow("Arabic") << u"إذاعة نجوم إف إم"_s << u"إ"_s;
        QTest::newRow("Japanese") << u"東京ローファイ"_s << u"東"_s;
        QTest::newRow("Thai") << u"สถานีวิทยุ กรุงเทพ"_s << u"ส"_s;
        QTest::newRow("Latin then Arabic") << u"Raag راگ"_s << u"R"_s;
        QTest::newRow("only a number") << u"Radio 538"_s << u"5"_s;
        QTest::newRow("only quiet words") << u"Radio FM"_s << u"R"_s;
    }

    void initials()
    {
        QFETCH(QString, name);
        QFETCH(QString, initials);
        QCOMPARE(initialsOf(name), initials);
    }

    void isolates()
    {
        constexpr QChar kFirstStrong(0x2068);
        constexpr QChar kPop(0x2069);
        QCOMPARE(isolated(QString()), QString());
        const QString arabic = u"إذاعة نجوم"_s;
        QCOMPARE(isolated(arabic), kFirstStrong + arabic + kPop);
        QVERIFY(hasRightToLeft(u"רדיו 88"_s));
        QVERIFY(!hasRightToLeft(u"Jazz Cellar 88"_s));
        QVERIFY(!hasRightToLeft(u"東京"_s));
        // A cut Arabic name keeps its whole name in a tooltip, without the marks.
        Line line(arabic + u" إف إم القاهرة الكبرى للموسيقى العربية"_s, tk::ui::Role::Body, tk::ui::Tone::Text);
        line.resize(60, line.sizeHint().height());
        line.show();
        QVERIFY(QTest::qWaitForWindowExposed(&line));
        line.repaint();
        QVERIFY(line.isCut());
        QCOMPARE(line.toolTip(), line.text());
    }

    void englishCounts()
    {
        QCOMPARE(plural("radiobox::ui::FavouritesPage", "%Ln station(s)", 1), u"1 station"_s);
        QCOMPARE(plural("radiobox::ui::FavouritesPage", "%Ln station(s)", 12), u"12 stations"_s);
        QCOMPARE(plural("radiobox::ui::player", "%n minute(s)", 1), u"1 minute"_s);
        QCOMPARE(plural("radiobox::ui::ImportReadSheet", "%Ln is/are already in your favourites and left out.", 3),
                 u"3 are already in your favourites and are left out."_s);
    }

    // The smallest window the largest text allows, names in many scripts: every place, Now
    // playing and the results cut nothing without a tooltip, and nothing lies outside its parent.
    void smallestWindowLargestText()
    {
        const qreal was = tk::ui::textSize();
        tk::ui::setTextSize(1.5);
        tk::ui::setTheme(tk::ui::Theme::Light);
        {
            Window w(QSize(1, 1));
            // A row of cards or a sheet's first fields keep their room.
            QVERIFY2(w.window.height() >= 500, qPrintable(u"the window gets %1 px low"_s.arg(w.window.height())));
            w.data.apply(u"bar:recording"_s);
            const auto check = [&w](const QString& where) {
                QTest::qWait(400);
                const QStringList faults = tk::ui::testing::clippedText(&w.window) +
                                           tk::ui::testing::overlaps(&w.window);
                QVERIFY2(faults.isEmpty(), qPrintable(where + u": "_s + faults.join(u'\n')));
            };
            for (int place : {MainWindow::Home, MainWindow::Browse, MainWindow::Favourites, MainWindow::History,
                              MainWindow::Recordings}) {
                w.window.openPlace(place);
                check(u"place %1"_s.arg(place));
            }
            model::SearchQuery query;
            query.text = u"jazz"_s;
            w.window.openResults(query);
            check(u"results"_s);
            w.window.toggleNowPlaying();
            check(u"now playing"_s);
        }
        tk::ui::setTextSize(was);
    }

    // A right-to-left window mirrors: the rail on the right, the places' words right of the
    // middle, nothing cut or out of place.
    void rightToLeft()
    {
        tk::ui::setTheme(tk::ui::Theme::Dark);
        Window w(QSize(1280, 800), Qt::RightToLeft);
        const auto* rail = w.window.findChild<QWidget*>(u"rail"_s);
        QVERIFY(rail != nullptr);
        QVERIFY2(rail->mapTo(&w.window, QPoint(0, 0)).x() > w.window.width() / 2, "the rail stays on the left");
        const QStringList faults = tk::ui::testing::clippedText(&w.window) + tk::ui::testing::overlaps(&w.window);
        QVERIFY2(faults.isEmpty(), qPrintable(faults.join(u'\n')));
    }
};

QTEST_MAIN(TstUiText)
#include "tst_ui_text.moc"
