// A filter's list opens under its box, as wide as a menu at most and inside the window, wherever
// the box is and however many and however long its choices are.

#include "tk/ui/style.h"
#include "ui/look.h"
#include "ui/parts/choice_box.h"

#include <QApplication>
#include <QFile>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QSignalSpy>
#include <QDir>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace Qt::StringLiterals;
using namespace radiobox;

namespace {

// The widest a list's menu may be, in px at the base text size: a filter's menu in the mocks.
constexpr int kMostWidth = 240;

QStringList manyNames()
{
    QStringList names{u"Any style"_s};
    for (int i = 1; i < 12000; ++i) {
        names << u"Style %1"_s.arg(i);
    }
    names[6000] = u"A very long name "_s.repeated(18).left(300);
    return names;
}

bool isOpen(const ui::ChoiceBox* box)
{
    const QMenu* menu = box->openMenu();
    return menu != nullptr && menu->isVisible();
}

// The menu's box, without the room its shadow takes around it, on the screen.
QRect boxOf(const QMenu* menu)
{
    return menu->geometry().marginsRemoved(menu->contentsMargins());
}

} // namespace

class TestUiChoiceBox : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { tk::ui::init(*qApp, ui::lookConfig()); }

    void opensUnderItsBox_data()
    {
        QTest::addColumn<int>("windowWidth");
        QTest::addColumn<int>("windowHeight");
        QTest::addColumn<QString>("where");
        for (const QSize size : {QSize(1024, 700), QSize(1280, 800)}) {
            for (const char* where : {"left", "middle", "right", "bottom left", "bottom right"}) {
                QTest::addRow("%dx%d %s", size.width(), size.height(), where)
                    << size.width() << size.height() << QString::fromLatin1(where);
            }
        }
    }

    void opensUnderItsBox()
    {
        QFETCH(int, windowWidth);
        QFETCH(int, windowHeight);
        QFETCH(QString, where);

        QWidget window;
        window.resize(windowWidth, windowHeight);
        auto* box = new ui::ChoiceBox(&window);
        const QStringList names = manyNames();
        QStringList keys;
        for (qsizetype i = 0; i < names.size(); ++i) {
            keys << (i == 0 ? QString() : u"k%1"_s.arg(i));
        }
        box->setChoices(names, keys);
        box->setFindText(u"Find a style"_s);
        box->setCurrentKey(u"k6000"_s);
        box->resize(box->sizeHint());
        const int edge = tk::ui::scaled(16);
        const int x = where.endsWith(u"left"_s)    ? edge
                      : where.endsWith(u"right"_s) ? windowWidth - edge - box->width()
                                                   : (windowWidth - box->width()) / 2;
        const int y =
            where.startsWith(u"bottom"_s) ? windowHeight - edge - box->height() : tk::ui::scaled(220);
        box->move(x, y);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));

        box->showPopup();
        QMenu* menu = box->openMenu();
        QVERIFY(menu != nullptr);
        QTRY_VERIFY(menu->isVisible());
        const QRect list = boxOf(menu);
        const QRect inWindow(window.mapToGlobal(QPoint(0, 0)), window.size());
        const QRect from(box->mapToGlobal(QPoint(0, 0)), box->size());

        const QString seen = u"list %1, box %2, window %3"_s.arg(
            QDebug::toString(list), QDebug::toString(from), QDebug::toString(inWindow));
        QVERIFY2(inWindow.contains(list), qPrintable(seen));
        QVERIFY2(list.width() >= box->width(), qPrintable(seen));
        QVERIFY2(list.width() <= std::max(box->width(), tk::ui::scaled(kMostWidth)), qPrintable(seen));
        if (where.startsWith(u"bottom"_s)) {
            QVERIFY(list.bottom() < from.top());
        } else {
            QVERIFY(list.top() > from.bottom());
        }
        if (where.endsWith(u"right"_s)) {
            QVERIFY(list.right() <= inWindow.right());
            QVERIFY(list.left() < from.left() || list.right() >= from.right());
        } else {
            QCOMPARE(list.left(), from.left());
        }
        // The long list has a field to narrow it, and it has the keys.
        const QLineEdit* field = box->findField();
        QVERIFY(field != nullptr);
        QVERIFY(field->hasFocus());
        box->hidePopup();
        QTRY_VERIFY(box->openMenu() == nullptr);
    }

    void typingNarrowsAndEnterChooses()
    {
        QWidget window;
        window.resize(1024, 700);
        auto* box = new ui::ChoiceBox(&window);
        box->setChoices(manyNames(), [] {
            QStringList keys{QString()};
            for (int i = 1; i < 12000; ++i) {
                keys << u"k%1"_s.arg(i);
            }
            return keys;
        }());
        box->move(tk::ui::scaled(16), tk::ui::scaled(100));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QSignalSpy chosen(box, &ui::ChoiceBox::chosen);

        box->showPopup();
        QTRY_VERIFY(isOpen(box));
        QListView* list = box->openList();
        QVERIFY(list != nullptr);
        QLineEdit* field = box->findField();
        QVERIFY(field != nullptr);
        field->setText(u"style 1199"_s);
        QCOMPARE(list->model()->rowCount(), 11);
        QTest::keyClick(field, Qt::Key_Down);
        QTest::keyClick(field, Qt::Key_Return);
        QCOMPARE(chosen.count(), 1);
        QCOMPARE(box->currentKey(), u"k11990"_s);
        QTRY_VERIFY(box->openMenu() == nullptr);

        // Esc empties the field first, then closes the list without choosing.
        box->showPopup();
        QTRY_VERIFY(isOpen(box));
        QLineEdit* again = box->findField();
        QVERIFY(again != nullptr);
        again->setText(u"rock"_s);
        QTest::keyClick(again, Qt::Key_Escape);
        QVERIFY(again->text().isEmpty());
        QVERIFY(isOpen(box));
        QTest::keyClick(again, Qt::Key_Escape);
        QTRY_VERIFY(box->openMenu() == nullptr);
        QCOMPARE(chosen.count(), 1);
        QCOMPARE(box->currentKey(), u"k11990"_s);
    }

    void aShortListHasNoField()
    {
        QWidget window;
        window.resize(1024, 700);
        auto* box = new ui::ChoiceBox(&window);
        box->setChoices({u"Any quality"_s, u"64 kbps or better"_s, u"128 kbps or better"_s},
                        {QString(), u"64"_s, u"128"_s});
        box->move(tk::ui::scaled(16), tk::ui::scaled(100));
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        box->showPopup();
        QTRY_VERIFY(isOpen(box));
        QVERIFY(box->findField() == nullptr);
        QListView* list = box->openList();
        QVERIFY(list != nullptr);
        QCOMPARE(list->model()->rowCount(), 3);
        QSignalSpy chosen(box, &ui::ChoiceBox::chosen);
        const QModelIndex second = list->model()->index(2, 0);
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, list->visualRect(second).center());
        QCOMPARE(chosen.count(), 1);
        QCOMPARE(box->currentKey(), u"128"_s);
    }
};

// The offscreen screen is 800 by 600 unless told otherwise, and a menu is kept on its screen.
int main(int argc, char** argv)
{
    QTemporaryDir dir;
    QFile screen(dir.filePath(u"screen.json"_s));
    if (!screen.open(QIODevice::WriteOnly) ||
        screen.write(R"({ "screens": [ { "name": "test", "x": 0, "y": 0, "width": 2560, "height": 1600, )"
                     R"("logicalDpi": 96, "dpr": 1 } ] })") < 0) {
        return 1;
    }
    screen.close();
    // Named from the folder it is in: Qt splits the platform's options at every colon, so a
    // Windows path (C:/...) would be cut at its drive.
    QDir::setCurrent(dir.path());
    qputenv("QT_QPA_PLATFORM", "offscreen:configfile=screen.json");
    QApplication app(argc, argv);
    TestUiChoiceBox test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_ui_choice_box.moc"
