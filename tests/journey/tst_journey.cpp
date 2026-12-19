// Journeys through the app as a person takes them: find, play, keep, record, look back, set
// timers and settings, and leave. Each runs with the pointer, or with the keyboard alone
// (RADIOBIRD_JOURNEY_INPUT=keys), on the real station list when the run is given a copy
// (RADIOBIRD_JOURNEY_CATALOGUE) and on the invented stations otherwise.

#include "journey.h"
#include "journey_app.h"

#include "../player_fake_station.h"
#include "core/app_paths.h"
#include "core/profile.h"
#include "core/single_instance.h"
#include "tk/ui/style.h"
#include "ui/look.h"
#include "ui/shell/desk.h"
#include "ui/shell/tray.h"

#include <QAbstractButton>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QJsonObject>
#include <QLineEdit>
#include <QMenu>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUrl>

using namespace Qt::StringLiterals;
using namespace radiobird;
using journey::App;
using journey::Journey;
using journey::Match;

// A step a person could not take, or a screen that says something wrong: the picture and the
// log are kept, and the words on screen are in the message.
#define STEP(cond, what)                                                                                               \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            j.shot(u"FAILED "_s + (what));                                                                             \
            j.writeLog();                                                                                              \
            QFAIL(qPrintable(QString(what) + u"\n  on screen: "_s + j.screenText()));                                 \
        }                                                                                                              \
    } while (false)

namespace {

/// Links the app hands to the desktop, caught so no browser or file manager opens.
class Opened : public QObject
{
    Q_OBJECT

public:
    QList<QUrl> urls;

public Q_SLOTS:
    void open(const QUrl& url) { urls << url; }
};

/// The stations a person sees: a part that has a name and its own More button.
QList<QWidget*> stations(bool wide)
{
    QList<QWidget*> out;
    const auto tops = QApplication::topLevelWidgets();
    for (QWidget* top : tops) {
        if (!top->isVisible()) {
            continue;
        }
        const auto all = top->findChildren<QWidget*>();
        for (QWidget* w : all) {
            if (w->focusPolicy() == Qt::NoFocus || !Journey::shown(w) || Journey::nameOf(w).isEmpty() ||
                (w->width() > 3 * w->height()) != wide) {
                continue;
            }
            const auto parts = w->findChildren<QWidget*>(Qt::FindDirectChildrenOnly);
            if (std::any_of(parts.begin(), parts.end(),
                            [](const QWidget* b) { return Journey::nameOf(b) == u"More"; })) {
                out << w;
            }
        }
    }
    std::sort(out.begin(), out.end(), [](const QWidget* a, const QWidget* b) {
        const QPoint pa = a->mapToGlobal(QPoint());
        const QPoint pb = b->mapToGlobal(QPoint());
        return pa.y() != pb.y() ? pa.y() < pb.y() : pa.x() < pb.x();
    });
    return out;
}

/// The station rows a person sees, top to bottom.
QList<QWidget*> rows()
{
    return stations(true);
}

/// The station cards, row by row.
QList<QWidget*> cards()
{
    return stations(false);
}

QString playingName(const Journey& j)
{
    QWidget* bar = j.find(u"Playing"_s);
    if (bar == nullptr) {
        return {};
    }
    const auto labels = bar->findChildren<QWidget*>();
    for (QWidget* w : labels) {
        const QString words = Journey::wordsOf(w);
        if (!words.isEmpty() && Journey::shown(w)) {
            return words;
        }
    }
    return {};
}

} // namespace

class TstJourney : public QObject
{
    Q_OBJECT

private:
    Opened m_opened;

    [[nodiscard]] static QString name(const QString& journeyName)
    {
        return journeyName + (journey::keysOnly() ? u"-keys"_s : u"-mouse"_s) +
               (journey::wantsReal() ? u"-real"_s : u"-demo"_s);
    }

    static void start(Journey& j) { j.setKeysOnly(journey::keysOnly()); }

    static void finish(Journey& j)
    {
        j.writeLog();
        if (journey::keysOnly()) {
            QVERIFY2(j.focusFaults().isEmpty(), qPrintable(j.focusFaults().join(u'\n')));
        }
    }

    /// Search as a person does: into the field at the top (Ctrl+K from the keyboard).
    static void search(Journey& j, const QString& text)
    {
        if (j.keysOnly()) {
            j.keys(QKeySequence(Qt::CTRL | Qt::Key_K));
        } else {
            j.click(u"Search"_s, Match::StartsWith);
        }
        j.keys(QKeySequence(QKeySequence::SelectAll));
        j.type(text);
    }

private Q_SLOTS:
    void initTestCase()
    {
        QDesktopServices::setUrlHandler(u"https"_s, &m_opened, "open");
        QDesktopServices::setUrlHandler(u"http"_s, &m_opened, "open");
        QDesktopServices::setUrlHandler(u"file"_s, &m_opened, "open");
    }

    void cleanupTestCase()
    {
        QDesktopServices::unsetUrlHandler(u"https"_s);
        QDesktopServices::unsetUrlHandler(u"http"_s);
        QDesktopServices::unsetUrlHandler(u"file"_s);
    }

    void init() { App::wipeProfile(); }

    void cleanup() { QCoreApplication::processEvents(); }

    // 1. First start: the welcome, a few styles, and Home with shelves for the country.
    void firstStart()
    {
        App app(!journey::wantsReal(), true);
        Journey j(&app.window(), journey::shotsDir(), name(u"1-first-start"_s));
        start(j);
        STEP(j.waitFor(u"Welcome to Radiobird"_s), u"the welcome shows on a first start"_s);
        j.shot(u"welcome"_s);
        STEP(j.focusFault().isEmpty(), u"the welcome has the keyboard: "_s + j.focusFault());
        STEP(j.sees(u"Where are you?"_s), u"the welcome asks where the listener is"_s);
        STEP(j.use(u"Jazz"_s), u"a style can be picked"_s);
        STEP(j.use(u"News"_s), u"a second style can be picked"_s);
        STEP(j.use(u"Start listening"_s), u"the welcome can be finished"_s);
        STEP(j.waitGone(u"Welcome to Radiobird"_s), u"the welcome goes away"_s);
        STEP(j.focusFault().isEmpty(), u"the keyboard is somewhere after the welcome: "_s + j.focusFault());
        // The real list has a shelf of the world's trending stations; the demo, of recent plays.
        STEP(j.waitFor(journey::wantsReal() ? u"Trending worldwide"_s : u"Recently played"_s), u"Home shows its shelves"_s);
        STEP(j.waitFor(u"Popular in India"_s), u"Home shows the stations of the listener's country"_s);
        STEP(QTest::qWaitFor([] { return !cards().isEmpty(); }, 5000), u"Home's shelves have stations"_s);
        // On a first start Home ends with "By style", the styles picked among them. The demo has
        // favourites and plays already, so its Home has no styles.
        if (journey::wantsReal()) {
            STEP(j.scrollTo(u"By style"_s), u"Home has its styles further down"_s);
            STEP(j.find(u"Jazz"_s) != nullptr && j.find(u"News"_s) != nullptr, u"Home's styles include the ones picked"_s);
        }
        j.shot(u"home after the welcome"_s);
        finish(j);
    }

    // 2. Find and play: typos and accents, a place, a style, the filters, sort, play.
    void findAndPlay()
    {
        App app(!journey::wantsReal());
        Journey j(&app.window(), journey::shotsDir(), name(u"2-find-and-play"_s));
        start(j);
        const bool real = journey::wantsReal();
        const QList<std::pair<QString, QString>> searches =
            real ? QList<std::pair<QString, QString>>{{u"bollywod"_s, u"Bollywood"_s},
                                                       {u"france inter"_s, u"France Inter"_s},
                                                       {u"cafe del mar"_s, u"Café del Mar"_s},
                                                       {u"Paris"_s, u"Paris"_s},
                                                       {u"jazz"_s, u"Jazz"_s}}
                 : QList<std::pair<QString, QString>>{{u"jaz"_s, u"Jazz"_s}};
        for (const auto& [typed, wanted] : searches) {
            search(j, typed);
            STEP(j.waitFor(wanted, 8000), u"a search for \""_s + typed + u"\" finds \""_s + wanted + u'"');
            // A typo nothing matches offers the spelling that does, one press away.
            if (j.sees(u"Did you mean:"_s)) {
                j.note(u"\""_s + typed + u"\" finds nothing but offers \""_s + wanted + u'"');
                STEP(j.use(wanted.toLower()), u"the suggestion can be taken"_s);
                STEP(j.waitFor(wanted, 8000), u"the suggestion finds \""_s + wanted + u'"');
            }
            STEP(QTest::qWaitFor([] { return !rows().isEmpty(); }, 8000), u"the results for \""_s + typed + u"\" are rows of stations"_s);
            j.shot(u"results " + typed);
        }
        // Filters: a country, then a language; then the sort.
        STEP(j.use(u"Any country"_s), u"the country filter opens"_s);
        // A long list can be narrowed by typing; the demo's few countries need no field.
        if (j.waitFor(u"Find a country"_s, real ? 5000 : 1000)) {
            j.type(real ? u"Fran"_s : u"Ger"_s);
        } else {
            STEP(!real, u"the country list can be narrowed"_s);
        }
        STEP(j.pick(real ? u"France"_s : u"Germany"_s, Match::StartsWith), u"a country can be chosen"_s);
        STEP(j.waitFor(real ? u"France"_s : u"Germany"_s), u"the country chosen shows in its box"_s);
        STEP(j.use(u"Most popular"_s), u"the sort opens"_s);
        STEP(j.pick(u"Name"_s), u"a sort can be chosen"_s);
        STEP(QTest::qWaitFor(
                 [real] {
                     // The demo's one German jazz station is sorted too; the real list has many.
                     const QList<QWidget*> r = rows();
                     bool sorted = r.size() >= (real ? 3 : 1);
                     for (qsizetype i = 1; sorted && i < std::min<qsizetype>(r.size(), 6); ++i) {
                         sorted = QString::localeAwareCompare(Journey::nameOf(r.at(i - 1)), Journey::nameOf(r.at(i))) <= 0;
                     }
                     return sorted;
                 },
                 8000),
             u"the results are sorted by name"_s);
        // Play from the results.
        QWidget* first = rows().constFirst();
        const QString station = Journey::nameOf(first);
        STEP(j.use(first), u"a station in the results plays"_s);
        STEP(QTest::qWaitFor([&] { return playingName(j) == station; }, 5000),
             u"the bar names the station chosen: "_s + station + u", shows "_s + playingName(j));
        // Play from Home.
        STEP(j.use(u"Home"_s), u"Home opens from the rail"_s);
        STEP(QTest::qWaitFor([] { return !cards().isEmpty(); }, 5000), u"Home shows station cards"_s);
        QWidget* card = cards().constFirst();
        const QString cardName = Journey::nameOf(card);
        STEP(j.use(card), u"a card on Home plays"_s);
        STEP(QTest::qWaitFor([&] { return playingName(j) == cardName; }, 5000),
             u"the bar names the card's station: "_s + cardName + u", shows "_s + playingName(j));
        finish(j);
    }

    // 3. Keep: favourites from a row, a card, Now playing and the bar; Undo; folders; pin; order.
    void keepFavourites()
    {
        App app(!journey::wantsReal());
        Journey j(&app.window(), journey::shotsDir(), name(u"3-keep"_s));
        start(j);
        const bool real = journey::wantsReal();
        // Known to start with: no favourites (a fresh profile has none; the demo's are taken away).
        app.forgetFavourites();
        const int keptBefore = app.favouriteCount();
        STEP(keptBefore == 0, u"the journey starts with no favourites"_s);
        search(j, real ? u"jazz"_s : u"jaz"_s);
        STEP(QTest::qWaitFor([] { return rows().size() >= 2; }, 8000), u"the search lists stations"_s);
        // From a row's heart.
        // The first station not kept yet (the demo keeps some of its jazz already).
        QWidget* row = nullptr;
        for (QWidget* r : rows()) {
            if (row == nullptr && Journey::findIn(r, u"Add to Favourites"_s) != nullptr) {
                row = r;
            }
        }
        STEP(row != nullptr, u"the search lists a station not kept yet"_s);
        const QString fromRow = Journey::nameOf(row);
        STEP(j.use(Journey::findIn(row, u"Add to Favourites"_s)), u"a row's heart adds the station"_s);
        STEP(QTest::qWaitFor([&] { return Journey::findIn(row, u"Remove from Favourites"_s) != nullptr; }, 3000),
             u"the row's heart shows it is kept"_s);
        // From a card's menu on Home.
        STEP(j.use(u"Home"_s), u"Home opens"_s);
        STEP(QTest::qWaitFor([] { return !cards().isEmpty(); }, 5000), u"Home shows cards"_s);
        // A card of another station not kept yet: its menu says so (the demo's first cards are
        // its favourites).
        QWidget* card = nullptr;
        for (QWidget* c : cards()) {
            if (card != nullptr || Journey::nameOf(c) == fromRow) {
                continue;
            }
            STEP(j.menuOf(c), u"a card has a menu"_s);
            if (j.sees(u"Add to Favourites"_s)) {
                card = c;
            } else {
                j.key(Qt::Key_Escape);
            }
        }
        STEP(card != nullptr, u"Home has a card of a station not kept yet"_s);
        const QString fromCard = Journey::nameOf(card);
        STEP(j.pick(u"Add to Favourites"_s), u"the card's menu adds it"_s);
        STEP(j.menuOf(card), u"the card's menu opens again"_s);
        STEP(j.sees(u"Remove from Favourites"_s), u"the card's menu now offers to remove it"_s);
        j.key(Qt::Key_Escape);
        // From the bar and Now playing, on a third station: one that answers (a station on this
        // computer, added by its address), or any card on the invented list.
        FakeStation fake;
        fake.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 16000);
        fake.setStationName("Journey Test FM");
        QVERIFY(fake.listen());
        QString fromBar;
        if (real) {
            app.settings().setVolume(6);
            j.keys(QKeySequence(Qt::CTRL | Qt::Key_N));
            STEP(j.waitFor(u"Add a station"_s), u"Add a station opens by its key"_s);
            j.type(fake.url().toString());
            STEP(j.waitFor(u"Journey Test FM"_s, 10000), u"the station's name is read from its stream"_s);
            STEP(j.use(u"Add station"_s), u"the station is added"_s);
            fromBar = u"Journey Test FM"_s;
            STEP(j.waitFor(fromBar), u"the station added shows"_s);
            STEP(j.use(j.find(fromBar)), u"the station added plays"_s);
        } else {
            // A third station not kept yet, as its menu says (the demo starts with favourites).
            QWidget* other = nullptr;
            for (QWidget* c : cards()) {
                if (other != nullptr || Journey::nameOf(c) == fromRow || Journey::nameOf(c) == fromCard) {
                    continue;
                }
                STEP(j.menuOf(c), u"a card has a menu"_s);
                if (j.sees(u"Add to Favourites"_s)) {
                    other = c;
                }
                j.key(Qt::Key_Escape);
            }
            STEP(other != nullptr, u"Home has a third station not kept yet"_s);
            fromBar = Journey::nameOf(other);
            STEP(j.use(other), u"the third station plays"_s);
        }
        STEP(QTest::qWaitFor([&] { return playingName(j) == fromBar; }, 5000), u"the bar names the station"_s);
        QWidget* bar = j.find(u"Playing"_s);
        if (!real) {
            STEP(j.use(Journey::findIn(bar, u"Add to Favourites"_s)), u"the bar's heart adds the playing station"_s);
        }
        STEP(QTest::qWaitFor([&] { return Journey::findIn(bar, u"Remove from Favourites"_s) != nullptr; }, 3000),
             u"the bar's heart shows the station is kept"_s);
        STEP(j.use(Journey::findIn(bar, u"Remove from Favourites"_s)), u"the bar's heart removes it"_s);
        STEP(j.waitFor(u"Removed "_s + fromBar), u"a toast says it was removed, with a way back"_s);
        STEP(j.use(u"Undo"_s), u"the toast's Undo can be used"_s);
        STEP(QTest::qWaitFor([&] { return Journey::findIn(bar, u"Remove from Favourites"_s) != nullptr; }, 3000),
             u"Undo brings the favourite back"_s);
        STEP(j.use(u"Now playing"_s), u"Now playing opens"_s);
        STEP(j.waitFor(u"Earlier on this station"_s), u"Now playing shows"_s);
        QWidget* more = nullptr;
        for (QWidget* w : j.findAll(u"More"_s)) {
            if (!bar->isAncestorOf(w)) {
                more = w;
            }
        }
        STEP(more != nullptr, u"Now playing has More"_s);
        STEP(j.use(more), u"Now playing's More opens"_s);
        STEP(j.pick(u"Remove from Favourites"_s), u"Now playing's menu removes the favourite"_s);
        STEP(j.waitFor(u"Removed "_s + fromBar), u"a toast says it was removed"_s);
        STEP(j.use(more), u"Now playing's More opens again"_s);
        STEP(j.pick(u"Add to Favourites"_s), u"Now playing's menu adds it back"_s);
        STEP(QTest::qWaitFor([&] { return Journey::findIn(bar, u"Remove from Favourites"_s) != nullptr; }, 3000),
             u"the bar agrees it is kept"_s);
        // Favourites: three kept.
        STEP(j.use(u"Favourites"_s), u"Favourites opens"_s);
        const int keptNow = keptBefore + 3;
        STEP(j.waitFor(u"%1 stations"_s.arg(keptNow)), u"Favourites counts the three kept"_s);
        // A folder.
        STEP(j.use(u"New folder"_s), u"New folder opens"_s);
        STEP(j.waitFor(u"Make folder"_s), u"the New folder sheet shows"_s);
        j.type(u"Evening"_s);
        STEP(j.use(u"Make folder"_s), u"the folder is made"_s);
        STEP(j.waitFor(u"Evening"_s), u"the folder shows in the folder bar"_s);
        STEP(j.focusFault().isEmpty(), u"the keyboard is somewhere after New folder: "_s + j.focusFault());
        // Move a favourite into it from its menu, from all of them (a new folder may open empty).
        STEP(j.use(u"All"_s, Match::StartsWith), u"all favourites show"_s);
        STEP(j.scrollTo(fromCard), u"the card's station is in Favourites"_s);
        QWidget* kept = j.find(fromCard);
        STEP(j.menuOf(kept), u"a favourite has a menu"_s);
        STEP(j.pick(u"Move to a folder"_s), u"the menu offers Move to a folder"_s);
        STEP(QTest::qWaitFor([&] { return j.menu() != nullptr; }, 2000), u"the folders open"_s);
        STEP(j.pick(u"Evening"_s), u"the folder can be chosen"_s);
        STEP(j.use(u"Evening"_s, Match::StartsWith), u"the folder opens"_s);
        STEP(j.waitFor(fromCard), u"the folder holds the station moved"_s);
        // Rename and delete the folder: what a person would look for.
        QWidget* folder = j.find(u"Evening"_s, Match::StartsWith);
        if (folder != nullptr) {
            j.menuOf(folder);
        }
        const bool renames = j.sees(u"Rename"_s);
        if (j.menu() != nullptr) {
            j.key(Qt::Key_Escape);
        }
        QEXPECT_FAIL("", "a folder cannot be renamed or deleted: no control in the app or the mocks yet", Continue);
        QVERIFY(renames);
        // Pin and order.
        STEP(j.use(u"All"_s, Match::StartsWith), u"all favourites show again"_s);
        STEP(j.use(u"List"_s), u"Favourites shows as a list"_s);
        STEP(QTest::qWaitFor([keptNow] { return rows().size() == std::min(keptNow, 7) || rows().size() >= 7; }, 3000),
             u"the list shows the favourites"_s);
        // The third row: the last on a fresh profile, one further down on the demo.
        QWidget* last = rows().at(2);
        const QString lastName = Journey::nameOf(last);
        STEP(j.menuOf(last), u"the third favourite has a menu"_s);
        STEP(j.pick(u"Pin to the top"_s), u"it can be pinned"_s);
        STEP(QTest::qWaitFor([&] { return !rows().isEmpty() && Journey::nameOf(rows().constFirst()) == lastName; }, 3000),
             u"the pinned favourite comes first"_s);
        QWidget* second = rows().at(1);
        const QString secondName = Journey::nameOf(second);
        STEP(j.menuOf(second), u"the second favourite has a menu"_s);
        STEP(j.pick(u"Move down"_s), u"it can be moved down"_s);
        STEP(QTest::qWaitFor([&] { return Journey::nameOf(rows().at(2)) == secondName; }, 3000),
             u"Move down moved it"_s);
        if (!j.keysOnly()) {
            j.hover(rows().at(2));
            QWidget* grip = Journey::findIn(rows().at(2), u"Drag to reorder"_s);
            STEP(grip != nullptr, u"a row has a grip to drag"_s);
            // The grip takes the press and starts the desktop's drag (the list's grip let the
            // pointer through to its row before, so a drag never began).
            STEP(j.drag(grip, rows().at(1), QPoint(rows().at(1)->width() / 2, 2)), u"the grip can be dragged"_s);
            // Offscreen the desktop's drag finds no window to drop on, so where it lands is seen
            // only on a real desktop.
            if (QGuiApplication::platformName() != u"offscreen") {
                STEP(QTest::qWaitFor([&] { return Journey::nameOf(rows().at(1)) == secondName; }, 3000),
                     u"the drag moved the favourite up"_s);
            }
        }
        finish(j);
    }

    // 4. A station by its address: add, edit, play.
    void addByAddress()
    {
        FakeStation fake;
        fake.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 16000);
        fake.setTitle("StreamTitle='Journey Artist - Journey Song';");
        fake.setStationName("Journey Test FM");
        QVERIFY(fake.listen());
        App app(!journey::wantsReal());
        app.settings().setVolume(6);
        Journey j(&app.window(), journey::shotsDir(), name(u"4-add-by-address"_s));
        start(j);
        if (j.keysOnly()) {
            j.keys(QKeySequence(Qt::CTRL | Qt::Key_N));
        } else {
            STEP(j.click(u"Add station"_s), u"Add station is at the top"_s);
        }
        STEP(j.waitFor(u"Add a station"_s), u"the Add a station sheet opens"_s);
        STEP(j.focusFault().isEmpty(), u"the sheet has the keyboard: "_s + j.focusFault());
        j.type(fake.url().toString());
        if (!journey::wantsReal()) {
            finish(j);
            return;
        }
        STEP(j.waitFor(u"Plays."_s, 10000, Match::StartsWith), u"the address is checked and plays"_s);
        STEP(j.waitFor(u"Journey Test FM"_s, 5000), u"the name is read from the stream"_s);
        STEP(j.use(u"Add station"_s), u"the station is added"_s);
        STEP(j.waitGone(u"Add a station"_s), u"the sheet closes"_s);
        STEP(j.use(u"Favourites"_s), u"Favourites opens"_s);
        QWidget* station = j.find(u"Journey Test FM"_s);
        STEP(station != nullptr, u"the station added is in Favourites"_s);
        STEP(j.menuOf(station), u"it has a menu"_s);
        STEP(j.pick(u"Edit..."_s), u"it can be edited"_s);
        STEP(j.waitFor(u"Edit station"_s), u"the Edit station sheet opens"_s);
        QWidget* nameField = j.find(u"Journey Test FM"_s);
        STEP(nameField != nullptr, u"the name field shows the name"_s);
        if (j.keysOnly()) {
            STEP(j.tabToWidget(nameField), u"Tab reaches the name"_s);
        } else {
            j.click(nameField);
        }
        j.keys(QKeySequence(QKeySequence::SelectAll));
        j.type(u"Journey FM"_s);
        STEP(j.use(u"Save"_s), u"the change is saved"_s);
        STEP(j.waitFor(u"Journey FM"_s), u"the new name shows"_s);
        QWidget* renamed = j.find(u"Journey FM"_s);
        STEP(j.use(renamed), u"the station plays"_s);
        STEP(QTest::qWaitFor([&] { return playingName(j) == u"Journey FM"; }, 5000), u"the bar names it"_s);
        STEP(j.waitFor(u"Journey Song"_s, 15000), u"the bar shows the song it sends"_s);
        j.shot(u"playing"_s);
        finish(j);
    }

    // The Tab order of every place, round from the rail and back, into tab-<place>.txt: it must
    // follow the reading order and stop only on parts in sight.
    void tabOrder()
    {
        const QString dir = journey::shotsDir();
        if (dir.isEmpty()) {
            QSKIP("no folder for the lists (RADIOBIRD_JOURNEY_SHOTS)");
        }
        App app(!journey::wantsReal());
        Journey j(&app.window(), dir, name(u"tab-order"_s));
        j.setKeysOnly(true);
        const QStringList places{u"Home"_s, u"Browse"_s, u"Favourites"_s, u"History"_s, u"Recordings"_s, u"Results"_s};
        for (const QString& place : places) {
            QWidget* item = j.find(place == u"Results" ? u"Browse"_s : place);
            QVERIFY(item != nullptr);
            j.click(item);
            if (place == u"Results") {
                search(j, u"jazz"_s);
                QVERIFY(QTest::qWaitFor([] { return rows().size() > 3; }, 8000));
            } else if (place == u"Home" || place == u"Browse") {
                // As a person waits for the stations to show.
                QVERIFY(QTest::qWaitFor([] { return cards().size() > 3; }, 8000));
            }
            item->setFocus(Qt::TabFocusReason);
            QStringList stops;
            for (int i = 0; i < 90; ++i) {
                j.key(Qt::Key_Tab);
                QWidget* focus = QApplication::focusWidget();
                const QPoint at = focus != nullptr ? focus->mapTo(focus->window(), QPoint()) : QPoint();
                stops << u"%1 (%2,%3)"_s.arg(j.focusName()).arg(at.x()).arg(at.y());
                if (focus == item) {
                    break;
                }
            }
            QFile out(QDir(dir).filePath(u"tab-"_s + place.toLower() + u".txt"_s));
            QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Text));
            out.write((stops.join(u'\n') + u"\n\nFaults:\n"_s + j.focusFaults().join(u'\n')).toUtf8());
        }
        j.writeLog();
    }

    void accessibilityTree()
    {
        const QString dir = journey::shotsDir();
        if (dir.isEmpty()) {
            QSKIP("no folder for the trees (RADIOBIRD_JOURNEY_SHOTS)");
        }
        App app(!journey::wantsReal());
        Journey j(&app.window(), dir, name(u"tour"_s));
        const QStringList places{u"Home"_s, u"Browse"_s, u"Favourites"_s, u"History"_s, u"Recordings"_s};
        for (int place = 0; place < places.size(); ++place) {
            app.window().openPlace(place);
            QTest::qWait(300);
            j.shot(places.at(place));
            QFile out(QDir(dir).filePath(u"a11y-"_s + places.at(place).toLower() + u".txt"_s));
            QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Text));
            out.write(Journey::accessibleTree(&app.window()).toUtf8());
        }
        j.writeLog();
    }
};

int main(int argc, char* argv[])
{
    // A throwaway home: nothing of the user's is read or written.
    QTemporaryDir home;
    const QString root = qEnvironmentVariable("RADIOBIRD_JOURNEY_HOME", home.path());
    for (const char* sub : {"config", "data", "cache", "run"}) {
        QDir(root).mkpath(QString::fromLatin1(sub));
    }
    QFile::setPermissions(root + u"/run"_s, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    qputenv("HOME", root.toUtf8());
    qputenv("XDG_CONFIG_HOME", (root + u"/config"_s).toUtf8());
    qputenv("XDG_DATA_HOME", (root + u"/data"_s).toUtf8());
    qputenv("XDG_CACHE_HOME", (root + u"/cache"_s).toUtf8());
    qputenv("XDG_RUNTIME_DIR", (root + u"/run"_s).toUtf8());
    if (qEnvironmentVariableIsEmpty("LANG")) {
        qputenv("LANG", "en_IN.UTF-8");
    }

    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(u"ktechpit"_s);
    QCoreApplication::setOrganizationDomain(u"ktechpit.com"_s);
    QCoreApplication::setApplicationName(core::applicationNameFor(u"radiobird"_s, u"journey"_s));
    if (!core::paths::ensure()) {
        return 2;
    }
    const QString catalogue = qEnvironmentVariable("RADIOBIRD_JOURNEY_CATALOGUE");
    const QString copy = QDir(core::paths::dataDir()).filePath(u"catalogue.sqlite"_s);
    if (!catalogue.isEmpty() && !QFile::exists(copy) && !QFile::copy(catalogue, copy)) {
        return 3;
    }
    QFile::setPermissions(copy, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    tk::ui::init(app, ui::lookConfig());
    tk::ui::setAnimationsOff(true);
    TstJourney test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_journey.moc"
