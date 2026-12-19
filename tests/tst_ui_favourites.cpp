// Favourites and the sheets that feed it: a folder shows its own stations, removing one says so
// with a way back, adding by address waits for the check and fills in what the stream says,
// an address with no stream cannot be added, editing keeps the folder, and import and export
// end on the page with a line that says what happened.

#include "tk/ui/choices.h"
#include "tk/ui/overlays.h"
#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "tk/ui/testing.h"
#include "ui/look.h"
#include "ui/model/fake_data.h"
#include "ui/model/sources.h"
#include "ui/pages/favourites_page.h"
#include "ui/parts/station_card.h"
#include "ui/shell/main_window.h"
#include "ui/sheets/station_sheet.h"
#include "ui/sheets/transfer_sheets.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace radiobird::ui;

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
        window.openPlace(MainWindow::Favourites);
        QCoreApplication::processEvents();
    }

    [[nodiscard]] FavouritesPage* page() const { return window.favouritesPage(); }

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

QString folderId(model::Library& library, const QString& name)
{
    for (const model::Folder& f : library.folders()) {
        if (f.name == name) {
            return f.id;
        }
    }
    return {};
}

} // namespace

class TstUiFavourites : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        tk::ui::init(*qApp, lookConfig());
        tk::ui::setAnimationsOff(true);
        tk::ui::setTheme(tk::ui::Theme::Dark);
    }

    void aFolderShowsItsOwn()
    {
        Window w;
        QCOMPARE(w.page()->cards().size(), w.data.library()->favouriteCount({}));
        const QString work = folderId(*w.data.library(), u"Work"_s);
        QVERIFY(!work.isEmpty());
        w.page()->openFolder(work);
        QCoreApplication::processEvents();
        QCOMPARE(w.page()->cards().size(), w.data.library()->favouriteCount(work));
        w.page()->setView(FavouritesPage::View::List);
        QCoreApplication::processEvents();
        QVERIFY(w.page()->row(0) != nullptr);
        w.faultless();
    }

    void aFolderNameIsShownAsTyped()
    {
        Window w;
        w.data.library()->addFolder(u"Jazz %1 %2"_s);
        QCoreApplication::processEvents();
        QStringList labels;
        for (QAbstractButton* b : w.page()->findChildren<QAbstractButton*>()) {
            if (qobject_cast<tk::ui::SegmentBox*>(b->parentWidget()) != nullptr) {
                labels << b->text();
            }
        }
        QVERIFY2(labels.contains(u"Jazz %1 %2 0"_s), qPrintable(labels.join(u" | ")));
    }

    void theViewChoiceIsTold()
    {
        Window w;
        QSignalSpy chosen(w.page(), &FavouritesPage::viewChosen);
        QAbstractButton* list = nullptr;
        for (QAbstractButton* b : w.page()->findChildren<QAbstractButton*>()) {
            if (b->text() == u"List"_s && qobject_cast<tk::ui::SegmentBox*>(b->parentWidget()) != nullptr) {
                list = b;
            }
        }
        QVERIFY(list != nullptr);
        list->click();
        QCOMPARE(chosen.size(), 1);
        QCOMPARE(w.page()->view(), FavouritesPage::View::List);
        // Set from the saved choice: nothing to tell.
        w.page()->setView(FavouritesPage::View::Cards);
        QCOMPARE(chosen.size(), 1);
    }

    void removingSaysSoAndUndoes()
    {
        Window w;
        const int before = w.data.library()->favouriteCount({});
        const model::Station city = model::FakeData::station(u"city"_s);
        QVERIFY(w.data.library()->isFavourite(city.id));
        w.window.changeFavourite(city, false);
        QCoreApplication::processEvents();
        QCOMPARE(w.data.library()->favouriteCount({}), before - 1);
        QCOMPARE(w.toasts(), QStringList{u"Removed %1 from Favourites."_s.arg(city.name)});
        auto* toast = w.window.findChild<tk::ui::Toast*>();
        QVERIFY(toast != nullptr && toast->actionButton() != nullptr);
        toast->actionButton()->click();
        QCoreApplication::processEvents();
        QVERIFY(w.data.library()->isFavourite(city.id));
        QCOMPARE(w.page()->cards().size(), before);
    }

    void addingWaitsForTheCheck()
    {
        Window w;
        w.data.library()->setChecksHeld(true);
        StationSheet* sheet = w.window.openAddStation();
        QVERIFY(!sheet->primaryButton()->isEnabled());
        sheet->address()->setText(u"https://stream.radiozindagi.example/live.mp3"_s);
        sheet->checkNow();
        QCoreApplication::processEvents();
        QCOMPARE(sheet->check(), StationSheet::Check::Checking);
        QVERIFY(!sheet->primaryButton()->isEnabled());

        w.data.library()->answerCheck();
        QCoreApplication::processEvents();
        QCOMPARE(sheet->check(), StationSheet::Check::Plays);
        QCOMPARE(sheet->name()->text(), u"Radio Zindagi Lucknow"_s);
        QCOMPARE(sheet->style()->text(), u"Hindi pop"_s);
        QVERIFY(sheet->primaryButton()->isEnabled());
        w.faultless();

        const int before = w.data.library()->favouriteCount({});
        sheet->primaryButton()->click();
        QCoreApplication::processEvents();
        QCOMPARE(w.data.library()->favouriteCount({}), before + 1);
        QCOMPARE(w.toasts(), QStringList{u"Added Radio Zindagi Lucknow to Favourites."_s});
    }

    void noStreamCannotBeAdded()
    {
        Window w;
        StationSheet* sheet = w.window.openAddStation();
        sheet->address()->setText(u"https://radio.example.org/listen"_s);
        sheet->checkNow();
        QTRY_COMPARE(sheet->check(), StationSheet::Check::Fails);
        QVERIFY(!sheet->primaryButton()->isEnabled());
        sheet->name()->setText(u"Mine"_s);
        QVERIFY(!sheet->primaryButton()->isEnabled());
    }

    void editingKeepsTheFolder()
    {
        Window w;
        const model::Station jazz = model::FakeData::station(u"jazz"_s);
        StationSheet* sheet = w.window.openEditStation(jazz);
        QVERIFY(sheet->isEditing());
        QCOMPARE(sheet->folder()->currentText(), u"Work"_s);
        QVERIFY(sheet->removeButton() != nullptr);
        QTRY_COMPARE(sheet->check(), StationSheet::Check::Plays);
        sheet->name()->setText(u"Jazz Cellar Lyon"_s);
        sheet->primaryButton()->click();
        QCoreApplication::processEvents();
        const model::Stations work = w.data.library()->favouritesIn(folderId(*w.data.library(), u"Work"_s));
        const auto kept = std::find_if(work.cbegin(), work.cend(),
                                       [&jazz](const model::Station& s) { return s.id == jazz.id; });
        QVERIFY(kept != work.cend());
        QCOMPARE(kept->name, u"Jazz Cellar Lyon"_s);
    }

    void importEndsInItsFolder()
    {
        Window w;
        ImportSheet* pick = w.window.openImport();
        QVERIFY(pick != nullptr);
        w.faultless();
        ImportReadSheet* read = w.window.openImportRead(u"/home/asha/Downloads/my-stations.m3u"_s, {});
        QCOMPARE(read->primaryButton()->text(), u"Import 27 stations"_s);
        QCOMPARE(read->destination()->currentText(), u"A new folder: my-stations"_s);
        QVERIFY(read->checkEach()->isChecked());
        read->primaryButton()->click();
        QCoreApplication::processEvents();
        QCOMPARE(w.page()->folder(), folderId(*w.data.library(), u"my-stations"_s));
        QCOMPARE(w.toasts(), QStringList{u"Imported 27 stations into my-stations."_s});
    }

    void exportNamesTheFile()
    {
        Window w;
        ExportSheet* sheet = w.window.openExport();
        QCOMPARE(sheet->suggestedName(), u"radiobird-favourites.opml"_s);
        QCOMPARE(sheet->primaryButton()->text(), u"Export..."_s);
        sheet->backupChoice()->setChecked(true);
        QCOMPARE(sheet->primaryButton()->text(), u"Back up..."_s);
        QCOMPARE(sheet->suggestedName(), u"radiobird-backup.json"_s);
        sheet->favouritesChoice()->setChecked(true);
        QTemporaryDir dir;
        QVERIFY(sheet->saveTo(dir.filePath(sheet->suggestedName())).ok());
        QCoreApplication::processEvents();
        QCOMPARE(w.toasts(), QStringList{u"Saved 12 favourites as radiobird-favourites.opml."_s});
    }

    void emptyOffersAWayIn()
    {
        Window w;
        w.data.apply(u"fav:empty"_s);
        QCoreApplication::processEvents();
        QVERIFY(w.page()->isEmpty());
        w.faultless();
    }
};

QTEST_MAIN(TstUiFavourites)
#include "tst_ui_favourites.moc"
