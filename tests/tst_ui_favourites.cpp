// Favourites and the sheets that feed it: a folder shows its own stations, removing one says so
// with a way back, adding by address waits for the check and fills in what the stream says,
// an address with no stream cannot be added, editing keeps the folder, and import and export
// end on the page with a line that says what happened.

#include "tk/ui/choices.h"
#include "tk/ui/overlays.h"
#include "tk/ui/style.h"
#include "tk/ui/surfaces.h"
#include "tk/ui/testing.h"
#include "tk/ui/text.h"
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
#include <QMenu>
#include <QLabel>
#include <QAction>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>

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

bool says(const QWidget* sheet, const QString& words)
{
    const auto labels = sheet->findChildren<QLabel*>();
    // A paragraph's words come in its markup.
    return std::any_of(labels.begin(), labels.end(), [&words](const QLabel* l) {
        return l->text() == words || (l->textFormat() != Qt::PlainText && l->text().contains(u'>' + words + u'<'));
    });
}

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
        // The list knows the address: it is kept as that station, and the sheet says so.
        QVERIFY(sheet->listedLine()->isVisible());
        QCOMPARE(sheet->listedLine()->text(),
                 u"Radio Zindagi Lucknow is in the station list: it is kept as that station, with its picture, "
                 "place and votes. The name and style can still be changed."_s);
        w.faultless();

        const int before = w.data.library()->favouriteCount({});
        sheet->primaryButton()->click();
        QCoreApplication::processEvents();
        QCOMPARE(w.data.library()->favouriteCount({}), before + 1);
        QCOMPARE(w.toasts(), QStringList{u"Added Radio Zindagi Lucknow to Favourites."_s});
    }

    void aChangedAddressForgetsTheListedStation()
    {
        Window w;
        StationSheet* sheet = w.window.openAddStation();
        sheet->address()->setText(u"https://stream.radiozindagi.example/live.mp3"_s);
        sheet->checkNow();
        QTRY_COMPARE(sheet->check(), StationSheet::Check::Plays);
        QVERIFY(sheet->listedLine()->isVisible());
        sheet->address()->setText(u"https://radio.example.org/listen"_s);
        sheet->checkNow();
        QVERIFY(!sheet->listedLine()->isVisible());
        QTRY_COMPARE(sheet->check(), StationSheet::Check::Fails);
        QVERIFY(!sheet->listedLine()->isVisible());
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
        // Editing a station never offers to make it another one.
        QVERIFY(!sheet->listedLine()->isVisible());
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
        // Files only in version 1: no other radio apps are listed.
        for (const QLabel* label : pick->findChildren<QLabel*>()) {
            for (const QString& app : {u"Shortwave"_s, u"Tuner"_s, u"Olivia"_s}) {
                QVERIFY2(!label->text().contains(app), qPrintable(label->text()));
            }
        }
        ImportReadSheet* read = w.window.openImportRead(u"/home/asha/Downloads/my-stations.m3u"_s, {});
        QCOMPARE(read->primaryButton()->text(), u"Import 27 stations"_s);
        QCOMPARE(read->destination()->currentText(), u"A new folder: my-stations"_s);
        QVERIFY(read->checkEach()->isChecked());
        read->primaryButton()->click();
        QCoreApplication::processEvents();
        QCOMPARE(w.page()->folder(), folderId(*w.data.library(), u"my-stations"_s));
        QCOMPARE(w.toasts(), QStringList{u"Imported 27 stations into my-stations."_s});
    }

    // The check after an import says what happened: a station that did not play once is not
    // marked (that takes tries on different days), so the line does not say it is.
    void theImportCheckTellsTheTruth()
    {
        Window w;
        Q_EMIT w.data.library()->importCheckProgress(3, 3, 2);
        QCoreApplication::processEvents();
        const auto* line = w.page()->findChild<tk::ui::StatusLine*>(u"importCheck"_s);
        QVERIFY(line != nullptr);
        QCOMPARE(line->text(), u"2 of the 3 imported stations did not play just now. They may answer later."_s);
    }

    void exportNamesTheFile()
    {
        Window w;
        ExportSheet* sheet = w.window.openExport();
        QCOMPARE(sheet->suggestedName(), u"radiobox-favourites.opml"_s);
        QCOMPARE(sheet->primaryButton()->text(), u"Export..."_s);
        sheet->backupChoice()->setChecked(true);
        QCOMPARE(sheet->primaryButton()->text(), u"Back up..."_s);
        QCOMPARE(sheet->suggestedName(), u"radiobox-backup.json"_s);
        sheet->favouritesChoice()->setChecked(true);
        QTemporaryDir dir;
        QVERIFY(sheet->saveTo(dir.filePath(sheet->suggestedName())).ok());
        QCoreApplication::processEvents();
        QCOMPARE(w.toasts(), QStringList{u"Saved 12 favourites as radiobox-favourites.opml."_s});
    }

    // A folder's menu comes from "..." beside the folders (only with a folder open), from a
    // right click and from the Menu key on its name.
    void aFolderHasItsMenu()
    {
        Window w;
        FavouritesPage* page = w.page();
        model::Library& library = *w.data.library();
        QVERIFY(!page->folderMoreButton()->isVisible());
        const QString work = folderId(library, u"Work"_s);
        page->openFolder(work);
        QCoreApplication::processEvents();
        QVERIFY(page->folderMoreButton()->isVisible());
        const auto menuNow = [] {
            for (QWidget* top : QApplication::topLevelWidgets()) {
                if (auto* menu = qobject_cast<QMenu*>(top); menu != nullptr && menu->isVisible() &&
                                                           menu->objectName() == u"folderMenu") {
                    return menu;
                }
            }
            return static_cast<QMenu*>(nullptr);
        };
        QTest::mouseClick(page->folderMoreButton(), Qt::LeftButton);
        QTRY_VERIFY(menuNow() != nullptr);
        QStringList items;
        for (const QAction* a : menuNow()->actions()) {
            if (!a->isSeparator() && !a->text().isEmpty()) {
                items << a->text();
            }
        }
        QCOMPARE(items, (QStringList{u"Rename..."_s, u"Delete folder..."_s}));
        menuNow()->close();
        QTRY_VERIFY(menuNow() == nullptr);
        // From the keyboard, on Hindi's name.
        QAbstractButton* hindi = page->folderChoices()->segment(3);
        QVERIFY(hindi != nullptr);
        hindi->setFocus(Qt::TabFocusReason);
        QSignalSpy deleting(page, &FavouritesPage::deleteFolderRequested);
        QTest::keyClick(hindi, Qt::Key_Menu);
        QTRY_VERIFY(menuNow() != nullptr);
        QTest::keyClick(menuNow(), Qt::Key_Down);
        QTest::keyClick(menuNow(), Qt::Key_Down);
        QTest::keyClick(menuNow(), Qt::Key_Return);
        QTRY_COMPARE(deleting.size(), 1);
        QCOMPARE(deleting.constFirst().constFirst().toString(), folderId(library, u"Hindi"_s));
        // All has no menu.
        QAbstractButton* all = page->folderChoices()->segment(0);
        all->setFocus(Qt::TabFocusReason);
        QTest::keyClick(all, Qt::Key_Menu);
        QCoreApplication::processEvents();
        QVERIFY(menuNow() == nullptr);
    }

    // Rename: the New folder sheet with the name to change.
    void aFolderCanBeRenamed()
    {
        Window w;
        model::Library& library = *w.data.library();
        const QString work = folderId(library, u"Work"_s);
        Q_EMIT w.page()->renameFolderRequested(work);
        QCoreApplication::processEvents();
        tk::ui::Sheet* sheet = nullptr;
        for (tk::ui::Sheet* s : w.window.sheetHost()->findChildren<tk::ui::Sheet*>()) {
            sheet = s->isOpen() ? s : sheet;
        }
        QVERIFY(sheet != nullptr);
        QVERIFY(says(sheet, u"Rename folder"_s));
        QCOMPARE(sheet->primaryButton()->text(), u"Rename"_s);
        auto* name = sheet->findChild<QLineEdit*>();
        QCOMPARE(name->text(), u"Work"_s);
        QVERIFY(name->hasFocus());
        QTest::keyClicks(name, u"Office"_s);
        sheet->primaryButton()->click();
        QTRY_COMPARE(folderId(library, u"Office"_s), work);
        QVERIFY(folderId(library, u"Work"_s).isEmpty());
        w.faultless();
    }

    // Delete asks, says what happens to the stations, does it, and Undo puts it all back.
    void aFolderCanBeDeletedAndBroughtBack()
    {
        Window w;
        model::Library& library = *w.data.library();
        const QString work = folderId(library, u"Work"_s);
        const int favourites = library.favouriteCount({});
        const int held = library.favouriteCount(work);
        QVERIFY(held > 0);
        const QList<model::Folder> before = library.folders();
        w.page()->openFolder(work);
        Q_EMIT w.page()->deleteFolderRequested(work);
        QCoreApplication::processEvents();
        tk::ui::Sheet* sheet = nullptr;
        for (tk::ui::Sheet* s : w.window.sheetHost()->findChildren<tk::ui::Sheet*>()) {
            sheet = s->isOpen() ? s : sheet;
        }
        QVERIFY(sheet != nullptr);
        QVERIFY(says(sheet, u"Delete the folder Work?"_s));
        QVERIFY(says(sheet, u"Its %1 stations stay in Favourites, in no folder."_s.arg(held)));
        sheet->primaryButton()->click();
        QTRY_VERIFY(folderId(library, u"Work"_s).isEmpty());
        // What the sheet said: the stations stay, in no folder.
        QCOMPARE(library.favouriteCount({}), favourites);
        QTRY_VERIFY(w.page()->folder().isEmpty());
        QVERIFY(!w.page()->folderMoreButton()->isVisible());
        QTRY_VERIFY(w.toasts().contains(u"Deleted the folder Work. Its stations stay in Favourites."_s));
        library.undoRemoveFolder();
        const QString back = folderId(library, u"Work"_s);
        QVERIFY(!back.isEmpty());
        QCOMPARE(library.favouriteCount(back), held);
        QCOMPARE(library.folders().size(), before.size());
        for (int i = 0; i < before.size(); ++i) {
            QCOMPARE(library.folders().at(i).name, before.at(i).name);
        }
        w.faultless();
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
