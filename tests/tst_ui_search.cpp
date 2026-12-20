// Browse and the search: typing opens the results with Browse still marked, filters narrow them
// and say so under the title, what the online list adds goes under the rows already there,
// nothing found offers the suggestions, emptying the field goes back, and a Browse chip opens
// its results with the field empty.

#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "tk/ui/testing.h"
#include "ui/look.h"
#include "ui/model/fake_data.h"
#include "ui/model/sources.h"
#include "ui/pages/browse_page.h"
#include "ui/pages/results_page.h"
#include "ui/parts/choice_box.h"
#include "ui/parts/flow_row.h"
#include "ui/shell/main_window.h"
#include "ui/shell/top_bar.h"

#include <QApplication>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobox::ui;

namespace {

struct Window
{
    model::FakeData data;
    MainWindow window{Sources{*data.catalogue(), *data.library(), *data.player()}};

    Window()
    {
        window.resize(1280, 800);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QCoreApplication::processEvents();
    }

    void type(const QString& text)
    {
        window.topBar()->search()->setText(text);
        QCoreApplication::processEvents();
    }

    [[nodiscard]] ResultsPage* results() const { return window.resultsPage(); }

    void faultless()
    {
        QTest::qWait(20);
        const QStringList faults = tk::ui::testing::allFaults(&window);
        QVERIFY2(faults.isEmpty(), qPrintable(faults.join(u'\n')));
    }
};

void choose(ChoiceBox* box, const QString& key)
{
    box->setCurrentKey(key);
    Q_EMIT box->chosen();
    QCoreApplication::processEvents();
}

} // namespace

class TstUiSearch : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        tk::ui::init(*qApp, lookConfig());
        tk::ui::setAnimationsOff(true);
        tk::ui::setTheme(tk::ui::Theme::Dark);
    }

    void typingOpensTheResults()
    {
        Window w;
        w.window.openPlace(MainWindow::Browse);
        w.type(u"jazz"_s);
        QCOMPARE(w.window.currentPlace(), int(MainWindow::Results));
        QCOMPARE(w.window.rail()->current(), int(MainWindow::Browse));
        QCOMPARE(w.results()->titleText(), u"Jazz"_s);
        QCOMPARE(w.results()->countText(), u"1,284 stations"_s);
        QCOMPARE(w.results()->rowCount(), 8);
        QCOMPARE(w.results()->stationAt(0).name, u"Jazz Cellar"_s);
        QVERIFY(!w.results()->showsNothingFound());
        w.faultless();

        w.type(u"jazz "_s);
        QCOMPARE(w.window.currentPlace(), int(MainWindow::Results));
        // Quotes typed round the words are not shown inside the heading's own.
        w.type(u"\"cellar jazz\""_s);
        QCOMPARE(w.results()->titleText(), u"\u201ccellar jazz\u201d"_s);

        w.type({});
        QCOMPARE(w.window.currentPlace(), int(MainWindow::Browse));
    }

    void filtersNarrowAndSaySo()
    {
        Window w;
        w.type(u"jazz"_s);
        choose(w.results()->quality(), u"192"_s);
        QCOMPARE(w.results()->query().minBitrate, 192);
        QCOMPARE(w.results()->countText(), u"5 stations, 192 kbps or better"_s);
        QCOMPARE(w.results()->rowCount(), 5);

        choose(w.results()->quality(), {});
        choose(w.results()->filter(model::ChoiceKind::Format), u"AAC"_s);
        QCOMPARE(w.results()->countText(), u"312 stations, AAC"_s);

        choose(w.results()->sort(), QString::number(int(model::Sort::Name)));
        QCOMPARE(w.results()->query().sort, model::Sort::Name);
        QCOMPARE(w.results()->query().format, u"AAC"_s);
        w.faultless();
    }

    void theOnlineListAddsBelow()
    {
        Window w;
        w.type(u"jazz"_s);
        choose(w.results()->quality(), u"192"_s);

        QVERIFY(w.data.apply(u"online:checking"_s));
        QCOMPARE(w.results()->online(), ResultsPage::Online::Checking);
        QCOMPARE(w.results()->countText(), u"5 stations, 192 kbps or better"_s);

        QVERIFY(w.data.apply(u"online:found"_s));
        QCOMPARE(w.results()->online(), ResultsPage::Online::Found);
        QCOMPARE(w.results()->countText(), u"8 stations, 192 kbps or better"_s);
        QCOMPARE(w.results()->rowCount(), 8);
        QCOMPARE(w.results()->stationAt(0).name, u"Jazz Cellar"_s);
        QVERIFY(!w.results()->stationAt(4).isNew);
        QVERIFY(w.results()->stationAt(5).isNew);
        QCOMPARE(w.results()->stationAt(5).name, u"Blue Note Lisboa"_s);
        w.faultless();

        choose(w.results()->quality(), {});
        QCOMPARE(w.results()->online(), ResultsPage::Online::Quiet);
        QVERIFY(w.data.apply(u"online:offline"_s));
        QCOMPARE(w.results()->online(), ResultsPage::Online::Offline);
        QCOMPARE(w.results()->countText(), u"1,284 stations"_s);
    }

    void anAnswerForAnotherSearchIsIgnored()
    {
        Window w;
        w.type(u"jazz"_s);
        QVERIFY(w.data.apply(u"online:checking"_s));
        w.type(u"jazz club"_s);
        Q_EMIT w.data.catalogue()->onlineSearchFinished(u"jazz"_s, {model::FakeData::station(u"lis"_s)});
        QCOMPARE(w.results()->online(), ResultsPage::Online::Quiet);
    }

    // A search that finds nothing, when a spelling close to it finds stations, shows those at
    // once and says so, with the words as typed one click away (leftovers after round 12).
    void aMisspellingShowsTheCorrectedResults()
    {
        Window w;
        w.type(u"bollywod"_s);
        QTRY_COMPARE(w.results()->query().text, u"bollywood"_s);
        QTRY_VERIFY(w.results()->rowCount() > 0);
        QVERIFY(!w.results()->showsNothingFound());
        QCOMPARE(w.window.topBar()->search()->text(), u"bollywod"_s);
        auto* correction = w.results()->findChild<QWidget*>(u"correction"_s);
        QVERIFY(correction != nullptr && correction->isVisible());
        bool said = false;
        QPushButton* instead = nullptr;
        for (QLabel* l : correction->findChildren<QLabel*>()) {
            said = said || (l->isVisible() && l->text() == u"Showing results for bollywood."_s);
        }
        for (QPushButton* b : correction->findChildren<QPushButton*>()) {
            if (b->isVisible() && b->text() == u"Search for bollywod instead"_s) {
                instead = b;
            }
        }
        QVERIFY(said);
        QVERIFY(instead != nullptr);
        w.faultless();

        // As typed: nothing found, and the spellings offered as before.
        instead->click();
        QTRY_VERIFY(w.results()->showsNothingFound());
        QCOMPARE(w.results()->query().text, u"bollywod"_s);
        QVERIFY(!correction->isVisible());
        QTRY_VERIFY(w.results()->findChild<QWidget*>(u"suggestions"_s) != nullptr);
        QTest::qWait(50);
        QCOMPARE(w.results()->query().text, u"bollywod"_s);
        w.faultless();

        // Other words typed: corrected again only when they need it.
        w.type(u"jazz"_s);
        QTRY_VERIFY(w.results()->rowCount() > 0);
        QCOMPARE(w.results()->query().text, u"jazz"_s);
        QVERIFY(!correction->isVisible());
        w.type(u"bollywod"_s);
        QTRY_COMPARE(w.results()->query().text, u"bollywood"_s);
        QVERIFY(correction->isVisible());
    }

    void nothingFoundOffersSuggestions()
    {
        Window w;
        int added = 0;
        connect(w.results(), &ResultsPage::addStationRequested, w.results(), [&added] { ++added; });
        w.type(u"radio zindgi lucknow"_s);
        // The closest spelling's stations first; the words as typed find nothing.
        QTRY_COMPARE(w.results()->query().text, u"radio zindagi"_s);
        QPushButton* instead = nullptr;
        for (QPushButton* b : w.results()->findChildren<QPushButton*>()) {
            if (b->isVisible() && b->text() == u"Search for radio zindgi lucknow instead"_s) {
                instead = b;
            }
        }
        QVERIFY(instead != nullptr);
        instead->click();
        QTRY_VERIFY(w.results()->showsNothingFound());
        QCOMPARE(w.results()->titleText(), u"\u201cradio zindgi lucknow\u201d"_s);
        QPushButton* suggestion = nullptr;
        QPushButton* add = nullptr;
        // The suggestions come once the list has answered.
        QTRY_VERIFY(w.results()->findChild<QWidget*>(u"suggestions"_s) != nullptr);
        for (QPushButton* b : w.results()->findChildren<QPushButton*>()) {
            if (!b->isVisible()) {
                continue;
            }
            if (b->text() == u"radio zindagi") {
                suggestion = b;
            } else if (b->text() == u"Add station by address") {
                add = b;
            }
        }
        QVERIFY(suggestion != nullptr);
        QVERIFY(add != nullptr);
        w.faultless();
        add->click();
        QCOMPARE(added, 1);
        suggestion->click();
        QCoreApplication::processEvents();
        QCOMPARE(w.window.topBar()->search()->text(), u"radio zindagi"_s);
    }

    void aBrowseChipOpensItsResults()
    {
        Window w;
        w.window.openPlace(MainWindow::Browse);
        w.faultless();
        QPushButton* india = nullptr;
        for (QPushButton* b : w.window.browsePage()->findChildren<QPushButton*>()) {
            if (b->text() == u"India 4,180") {
                india = b;
            }
        }
        QVERIFY(india != nullptr);
        india->click();
        QCoreApplication::processEvents();
        QCOMPARE(w.window.currentPlace(), int(MainWindow::Results));
        QCOMPARE(w.results()->query().country, u"IN"_s);
        QCOMPARE(w.results()->titleText(), u"India"_s);
        QVERIFY(w.window.topBar()->search()->text().isEmpty());
        w.window.goBack();
        QCOMPARE(w.window.currentPlace(), int(MainWindow::Browse));
    }

    // The user's own country leads By country, whatever its size (owner, 2026-12-20).
    void theHomeCountryComesFirst()
    {
        Window w;
        w.window.openPlace(MainWindow::Browse);
        const auto first = [&w] {
            for (const FlowRow* row : w.window.browsePage()->findChildren<FlowRow*>()) {
                if (row->objectName() == u"countryChips" && !row->parts().isEmpty()) {
                    return qobject_cast<QPushButton*>(row->parts().constFirst())->text();
                }
            }
            return QString();
        };
        QCOMPARE(first(), u"India 4,180"_s);
        w.data.catalogue()->setHomeCountryCode(u"JP"_s);
        QCoreApplication::processEvents();
        QCOMPARE(first(), u"Japan 640"_s);
        w.faultless();
    }

    // Filters chosen on one search stay for the next: when they are why nothing is found, the
    // page says so and offers to clear them, not a spelling that is fine (round 12).
    void nothingFoundWithFiltersOffersToClearThem()
    {
        Window w;
        w.type(u"jazz"_s);
        ChoiceBox* country = w.results()->filter(radiobox::ui::model::ChoiceKind::Country);
        country->setCurrentIndex(1);
        Q_EMIT country->chosen();
        const QString chosen = country->currentText();
        w.type(u"radio zindgi lucknow"_s);
        QVERIFY(w.results()->showsNothingFound());
        QPushButton* clear = nullptr;
        for (QPushButton* b : w.results()->findChildren<QPushButton*>()) {
            if (b->isVisible() && b->text() == u"Clear filters") {
                clear = b;
            }
        }
        QVERIFY(clear != nullptr);
        QVERIFY(w.results()->findChild<QLabel*>() != nullptr);
        bool named = false;
        for (QLabel* l : w.results()->findChildren<QLabel*>()) {
            named = named || (l->isVisible() && l->text().contains(chosen));
        }
        QVERIFY2(named, qPrintable(chosen));
        // Spellings are not offered, nor used, while the filters are why.
        QTest::qWait(200);
        QVERIFY(w.results()->findChild<QWidget*>(u"suggestions"_s) == nullptr);
        QCOMPARE(w.results()->query().text, u"radio zindgi lucknow"_s);
        QVERIFY(w.results()->showsNothingFound());
        w.faultless();
        clear->click();
        QCoreApplication::processEvents();
        QVERIFY(w.results()->query().country.isEmpty());
        QCOMPARE(country->currentIndex(), 0);
    }

    // A style's tile asks for it by the name it shows; the Style filter shows it chosen, and a
    // country chosen next keeps it (round 12: Lo-fi, whose key is "lo fi", read "Any style" and
    // was dropped as soon as a country was picked).
    void aStyleByItsNameStaysChosen()
    {
        Window w;
        ChoiceBox* style = w.results()->filter(radiobox::ui::model::ChoiceKind::Style);
        QStringList names{u"Any style"_s, u"Lo-fi"_s, u"Jazz"_s};
        QStringList keys{QString(), u"lo fi"_s, u"jazz"_s};
        style->setChoices(names, keys);
        radiobox::ui::model::SearchQuery query;
        query.style = u"lo-fi"_s;
        w.results()->setQuery(query);
        QCOMPARE(style->currentText(), u"Lo-fi"_s);
        QCOMPARE(w.results()->query().style, u"lo fi"_s);
        QCOMPARE(w.results()->titleText(), u"Lo-fi"_s);
        ChoiceBox* country = w.results()->filter(radiobox::ui::model::ChoiceKind::Country);
        country->setCurrentIndex(1);
        Q_EMIT country->chosen();
        QCOMPARE(w.results()->query().style, u"lo fi"_s);
        QVERIFY(!w.results()->query().country.isEmpty());
    }
};

QTEST_MAIN(TstUiSearch)
#include "tst_ui_search.moc"
