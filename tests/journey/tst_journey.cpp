// Journeys through the app as a person takes them: find, play, keep, record, look back, set
// timers and settings, and leave. Each runs with the pointer, or with the keyboard alone
// (RADIOBOX_JOURNEY_INPUT=keys), on the real station list when the run is given a copy
// (RADIOBOX_JOURNEY_CATALOGUE) and on the invented stations otherwise.

#include "../send_to_primary.h"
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
#include <QAbstractSlider>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QJsonObject>
#include <QLineEdit>
#include <QMenu>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUrl>

using namespace Qt::StringLiterals;
using namespace radiobox;
using journey::App;
using journey::Journey;
using journey::Match;

// A step a person could not take, or a screen that says something wrong: the picture and the
// log are kept, and the words on screen are in the message.
#define STEP(cond, what)                                                                                               \
    do {                                                                                                               \
        if (qEnvironmentVariableIsSet("RADIOBOX_JOURNEY_TRACE")) {                                                     \
            qInfo().noquote() << "step:" << QString(what);                                                             \
        }                                                                                                              \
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

/// Whether one of the first rows names `wanted`, case and accents aside: the rows of the new
/// search, not the last one's, which stay a moment under the new words.
bool rowsName(const QString& wanted)
{
    const auto folded = [](const QString& text) {
        QString out = text.normalized(QString::NormalizationForm_D).toCaseFolded();
        out.removeIf([](QChar c) { return c.category() == QChar::Mark_NonSpacing; });
        return out;
    };
    const QList<QWidget*> shown = rows().mid(0, 5);
    return std::any_of(shown.begin(), shown.end(),
                       [&](const QWidget* row) { return folded(Journey::nameOf(row)).contains(folded(wanted)); });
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

    /// The local test station: a tone, a song name and a station name, as a stream sends them.
    static void tune(FakeStation& fake)
    {
        fake.setAudio(playerTestFile(u"tone-1k.mp3"_s), "audio/mpeg", 16000);
        fake.setTitle("Journey Artist - Journey Song");
        fake.setStationName("Journey Test FM");
    }

    /// Something playing, started as a person does: on the real list the local test station,
    /// added by its address and played from Favourites; on the demo a station a search finds.
    /// Returns the station's name, empty if it did not play.
    static QString playSomething(Journey& j, const FakeStation& fake)
    {
        if (!journey::wantsReal()) {
            search(j, u"jaz"_s);
            if (!QTest::qWaitFor([] { return !rows().isEmpty(); }, 8000)) {
                return {};
            }
            QWidget* first = rows().constFirst();
            const QString station = Journey::nameOf(first);
            j.use(first);
            return QTest::qWaitFor([&] { return playingName(j) == station; }, 5000) ? station : QString();
        }
        if (j.keysOnly()) {
            j.keys(QKeySequence(Qt::CTRL | Qt::Key_N));
        } else {
            j.click(u"Add station"_s);
        }
        if (!j.waitFor(u"Add a station"_s)) {
            return {};
        }
        j.type(fake.url().toString());
        if (!j.waitFor(u"Journey Test FM"_s, 10000) || !j.use(u"Add station"_s) || !j.waitGone(u"Add a station"_s)) {
            return {};
        }
        j.use(u"Favourites"_s);
        if (!j.use(j.find(u"Journey Test FM"_s))) {
            return {};
        }
        // Playing, not still connecting: its song shows.
        return QTest::qWaitFor([&] { return playingName(j) == u"Journey Test FM"; }, 8000) &&
                       j.waitFor(u"Journey Artist - Journey Song"_s, 15000, Match::Exact)
                   ? u"Journey Test FM"_s
                   : QString();
    }

    /// A row of Recordings: a part with its own Delete button.
    static QList<QWidget*> recordingRows(const Journey& j)
    {
        QList<QWidget*> out;
        const auto deletes = j.findAll(u"Delete"_s);
        for (QWidget* d : deletes) {
            if (d->parentWidget() != nullptr && d->parentWidget()->focusPolicy() != Qt::NoFocus) {
                out << d->parentWidget();
            }
        }
        return out;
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
        STEP(j.waitFor(u"Welcome to Radiobox"_s), u"the welcome shows on a first start"_s);
        j.shot(u"welcome"_s);
        STEP(j.focusFault().isEmpty(), u"the welcome has the keyboard: "_s + j.focusFault());
        STEP(j.sees(u"Where are you?"_s), u"the welcome asks where the listener is"_s);
        STEP(j.use(u"Jazz"_s), u"a style can be picked"_s);
        STEP(j.use(u"News"_s), u"a second style can be picked"_s);
        STEP(j.use(u"Start listening"_s), u"the welcome can be finished"_s);
        STEP(j.waitGone(u"Welcome to Radiobox"_s), u"the welcome goes away"_s);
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
            STEP(QTest::qWaitFor([&wanted] { return rowsName(wanted); }, 8000),
                 u"the results for \""_s + typed + u"\" are rows of stations named \""_s + wanted + u'"');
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
        // Previous and next favourite, from the bar. A fresh profile keeps none yet.
        QWidget* next = j.find(u"Next favourite"_s);
        STEP(next != nullptr, u"the bar has Next favourite"_s);
        if (app.favouriteCount() >= 2) {
            const QString before = playingName(j);
            STEP(j.use(next), u"Next favourite can be used"_s);
            STEP(QTest::qWaitFor([&] { return playingName(j) != before && !playingName(j).isEmpty(); }, 5000),
                 u"Next favourite plays another station"_s);
            const QString after = playingName(j);
            STEP(j.use(u"Previous favourite"_s), u"Previous favourite can be used"_s);
            STEP(QTest::qWaitFor([&] { return playingName(j) != after && !playingName(j).isEmpty(); }, 5000),
                 u"Previous favourite plays another station"_s);
            j.note(u"favourites in turn: "_s + before + u" > "_s + after + u" > "_s + playingName(j));
        } else {
            j.note(u"with no favourites, Next favourite is "_s + (next->isEnabled() ? u"enabled"_s : u"greyed"_s) +
                   u": "_s + next->toolTip());
        }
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
        // The folders are made anew with the new count: the one to click is the new one.
        STEP(j.waitFor(u"Evening 1"_s, 5000, Match::Exact), u"the folder counts the station moved"_s);
        STEP(j.use(u"Evening"_s, Match::StartsWith), u"the folder opens"_s);
        STEP(j.waitFor(fromCard), u"the folder holds the station moved"_s);
        // Rename the folder, from "..." beside the folders or the Menu key on its name.
        const auto folderMenu = [&j](const QString& name) {
            if (j.keysOnly()) {
                return j.menuOf(j.find(name, Match::StartsWith));
            }
            return j.click(u"Folder: rename or delete"_s);
        };
        STEP(folderMenu(u"Evening"_s), u"the open folder has a menu"_s);
        STEP(j.pick(u"Rename..."_s), u"the folder's menu offers Rename"_s);
        STEP(j.waitFor(u"Rename folder"_s), u"the Rename folder sheet opens"_s);
        STEP(j.focusFault().isEmpty(), u"the sheet has the keyboard: "_s + j.focusFault());
        j.type(u"Night"_s);
        STEP(j.use(u"Rename"_s), u"the new name can be kept"_s);
        STEP(j.waitFor(u"Night 1"_s, 3000, Match::Exact), u"the folder shows its new name"_s);
        STEP(j.focusFault().isEmpty(), u"the keyboard is somewhere after Rename: "_s + j.focusFault());
        // Delete it: asked first, said what happens to its station, and Undo.
        STEP(folderMenu(u"Night"_s), u"the renamed folder has a menu"_s);
        STEP(j.pick(u"Delete folder..."_s), u"the folder's menu offers Delete folder"_s);
        STEP(j.waitFor(u"Delete the folder Night?"_s), u"deleting asks first"_s);
        STEP(j.sees(u"Its station stays in Favourites, in no folder."_s), u"it says what happens to the station"_s);
        STEP(j.use(u"Delete folder"_s), u"the folder can be deleted"_s);
        STEP(j.waitFor(u"Deleted the folder Night. Its station stays in Favourites."_s), u"a toast says so"_s);
        STEP(j.waitGone(u"Night 1"_s, 3000, Match::Exact), u"the folder goes"_s);
        STEP(j.sees(fromCard), u"its station is still in Favourites"_s);
        STEP(j.use(u"Undo"_s), u"the toast offers Undo"_s);
        STEP(j.waitFor(u"Night 1"_s, 3000, Match::Exact), u"Undo brings the folder back with its station"_s);
        STEP(j.focusFault().isEmpty(), u"the keyboard is somewhere after Undo: "_s + j.focusFault());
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
        fake.setTitle("Journey Artist - Journey Song");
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
        STEP(j.waitFor(u"Journey Artist - Journey Song"_s, 15000, Match::Exact), u"the bar shows the song it sends"_s);
        j.shot(u"playing"_s);
        finish(j);
    }

    // 5. Record: from the bar and from Now playing; see it in Recordings; its folder; delete, Undo.
    void record()
    {
        FakeStation fake;
        tune(fake);
        QVERIFY(fake.listen());
        App app(!journey::wantsReal());
        app.settings().setVolume(6);
        // The test station plays one song all along: with the usual "Leave out songs that did not
        // play from their start" nothing would be kept (and nothing says so: a question for the
        // owner), so this journey keeps them.
        app.settings().setRecordingSkipIncomplete(false);
        Journey j(&app.window(), journey::shotsDir(), name(u"5-record"_s));
        start(j);
        const QString station = playSomething(j, fake);
        STEP(!station.isEmpty(), u"a station plays"_s);
        // From the bar, for a few seconds.
        STEP(j.use(u"Record"_s), u"Record is in the bar"_s);
        STEP(j.waitFor(u"Stop recording"_s, 5000, Match::StartsWith), u"the bar's Record turns into Stop recording"_s);
        STEP(j.waitFor(u"Recording "_s, 5000, Match::StartsWith), u"the bar shows the recording's time"_s);
        if (journey::wantsReal()) {
            STEP(j.waitFor(u"Recording 00:03"_s, 8000, Match::StartsWith), u"the recording's time runs"_s);
        }
        j.shot(u"recording from the bar"_s);
        STEP(j.use(u"Stop recording"_s, Match::StartsWith), u"the recording can be stopped from the bar"_s);
        STEP(j.waitFor(u"Record"_s, 5000, Match::Exact), u"the bar offers Record again"_s);
        // From Now playing.
        STEP(j.use(u"Now playing"_s), u"Now playing opens from the bar"_s);
        STEP(j.waitFor(station, 5000), u"Now playing names the station"_s);
        STEP(j.use(u"Record"_s), u"Now playing has Record"_s);
        STEP(j.waitFor(u"Stop recording"_s, 5000, Match::StartsWith), u"Now playing's Record turns into Stop recording"_s);
        if (journey::wantsReal()) {
            STEP(j.waitFor(u"Recording 00:02"_s, 8000, Match::StartsWith), u"Now playing shows the time"_s);
        }
        STEP(j.use(u"Stop recording"_s, Match::StartsWith), u"the recording can be stopped from Now playing"_s);
        // Recordings.
        STEP(j.use(u"Recordings"_s), u"Recordings opens from the rail"_s);
        if (journey::wantsReal()) {
            // Each is a song, marked as incomplete, in Songs.
            STEP(QTest::qWaitFor([&] { return recordingRows(j).size() >= 2; }, 15000),
                 u"both recordings made are listed"_s);
            STEP(j.waitFor(u"Journey Artist - Journey Song (incomplete).mp3"_s, 5000, Match::Exact),
                 u"a recording is named after its song, marked incomplete"_s);
        }
        STEP(QTest::qWaitFor([&] { return !recordingRows(j).isEmpty(); }, 8000), u"Recordings lists files"_s);
        j.shot(u"recordings"_s);
        // Its folder, handed to the desktop.
        m_opened.urls.clear();
        STEP(j.use(u"Open folder"_s), u"Open folder is there"_s);
        STEP(QTest::qWaitFor([&] { return !m_opened.urls.isEmpty() && m_opened.urls.constLast().isLocalFile(); }, 3000),
             u"the folder is handed to the file manager"_s);
        // Delete, then Undo.
        const int before = static_cast<int>(recordingRows(j).size());
        QWidget* first = recordingRows(j).constFirst();
        const QString file = Journey::nameOf(first);
        if (j.keysOnly()) {
            STEP(j.tabToWidget(first), u"Tab reaches a recording"_s);
            j.key(Qt::Key_Delete);
        } else {
            j.hover(first);
            STEP(j.click(Journey::findIn(first, u"Delete"_s)), u"a recording has Delete"_s);
        }
        STEP(j.waitFor(u"Deleted "_s + file, 5000), u"the toast says which file was deleted"_s);
        STEP(QTest::qWaitFor([&] { return recordingRows(j).size() == before - 1; }, 3000), u"the row goes"_s);
        STEP(j.use(u"Undo"_s), u"the toast offers Undo"_s);
        STEP(QTest::qWaitFor([&] { return recordingRows(j).size() == before; }, 3000), u"Undo brings it back"_s);
        STEP(j.find(file) != nullptr, u"the file is back by its name"_s);
        STEP(j.focusFault().isEmpty(), u"the keyboard is somewhere after Undo: "_s + j.focusFault());
        finish(j);
    }

    // 6. History: find a song, copy it, search the web for it, export the list.
    void history()
    {
        FakeStation fake;
        tune(fake);
        QVERIFY(fake.listen());
        App app(!journey::wantsReal());
        app.settings().setVolume(6);
        Journey j(&app.window(), journey::shotsDir(), name(u"6-history"_s));
        start(j);
        const bool real = journey::wantsReal();
        if (real) {
            STEP(!playSomething(j, fake).isEmpty(), u"a station plays"_s);
            STEP(j.waitFor(u"Journey Song"_s, 15000), u"the bar shows the song"_s);
        }
        STEP(j.use(u"History"_s), u"History opens from the rail"_s);
        const QString song = real ? u"Journey Song"_s : u"Night Tram"_s;
        const QString artist = real ? u"Journey Artist"_s : u"Ines Morel"_s;
        STEP(j.waitFor(song, 8000), u"the song heard is in History"_s);
        if (j.keysOnly()) {
            j.keys(QKeySequence(Qt::CTRL | Qt::Key_F));
        } else {
            STEP(j.click(u"Search songs"_s), u"History has a search"_s);
        }
        j.type(song.left(5).toLower());
        STEP(j.waitFor(artist + u" - "_s + song, 5000, Match::Exact), u"the search finds the song"_s);
        QWidget* row = j.find(artist + u" - "_s + song);
        STEP(row != nullptr, u"the song's row is there"_s);
        // Copy.
        QApplication::clipboard()->clear();
        STEP(j.use(Journey::findIn(row, u"Copy artist and title"_s)), u"the row has Copy"_s);
        STEP(QTest::qWaitFor([&] { return QApplication::clipboard()->text() == artist + u" - "_s + song; }, 3000),
             u"the clipboard holds artist and title: "_s + QApplication::clipboard()->text());
        STEP(j.waitFor(u"Copied "_s, 3000, Match::StartsWith), u"a toast says it was copied"_s);
        // The web, handed to the browser (caught).
        m_opened.urls.clear();
        STEP(j.use(Journey::findIn(row, u"Search the web for this song"_s)), u"the row has Search the web"_s);
        STEP(QTest::qWaitFor([&] { return !m_opened.urls.isEmpty(); }, 3000), u"the browser is asked to search"_s);
        const QString asked = m_opened.urls.constLast().query(QUrl::FullyDecoded);
        STEP(asked.contains(song) && asked.contains(artist), u"the search is for the song: "_s + asked);
        // Export, through the save box.
        const QString saveAs = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
                                   .filePath(u"journey-songs.csv"_s);
        QDir().mkpath(QFileInfo(saveAs).absolutePath());
        QFile::remove(saveAs);
        bool sawBox = false;
        // The save box runs its own loop: a timer looks for it there, for as long as Export is
        // being reached and pressed, and types the name as a person would.
        QTimer watch;
        watch.setInterval(50);
        QObject::connect(&watch, &QTimer::timeout, &app.window(), [&] {
            const auto tops = QApplication::topLevelWidgets();
            for (QWidget* t : tops) {
                auto* box = qobject_cast<QFileDialog*>(t);
                if (box == nullptr || !box->isVisible()) {
                    continue;
                }
                watch.stop();
                sawBox = true;
                auto* nameField = box->findChild<QLineEdit*>(u"fileNameEdit"_s);
                if (nameField == nullptr) {
                    box->reject();
                    return;
                }
                nameField->selectAll();
                QTest::keyClicks(nameField, saveAs);
                QTest::keyClick(nameField, Qt::Key_Return);
                return;
            }
        });
        watch.start();
        const bool exported = j.use(u"Export..."_s);
        watch.stop();
        STEP(exported, u"History has Export"_s);
        STEP(sawBox, u"Export asks where to save"_s);
        STEP(j.waitFor(u"Saved "_s, 5000, Match::StartsWith), u"a toast says the list was saved"_s);
        STEP(j.waitFor(QFileInfo(saveAs).fileName(), 1000, Match::Contains), u"the toast names the file"_s);
        // The demo's library only counts; the real one writes the file.
        if (real) {
            QFile saved(saveAs);
            STEP(saved.open(QIODevice::ReadOnly), u"the file is there"_s);
            STEP(QString::fromUtf8(saved.readAll()).contains(song), u"the file holds the song"_s);
        }
        finish(j);
    }

    // 7. Timers: the sleep timer set, counting, off; an alarm set, changed and turned off.
    void timers()
    {
        FakeStation fake;
        tune(fake);
        QVERIFY(fake.listen());
        App app(!journey::wantsReal());
        app.settings().setVolume(6);
        Journey j(&app.window(), journey::shotsDir(), name(u"7-timers"_s));
        start(j);
        const QString station = playSomething(j, fake);
        STEP(!station.isEmpty(), u"a station plays"_s);
        STEP(j.use(u"Sleep timer"_s), u"the bar has Sleep timer"_s);
        STEP(j.waitFor(u"Stop playing after"_s), u"the sleep menu opens"_s);
        STEP(j.pick(u"15 minutes"_s), u"15 minutes can be chosen"_s);
        STEP(j.waitFor(u"15:00"_s, 3000, Match::Contains) || j.waitFor(u"14:5"_s, 3000, Match::Contains),
             u"the bar shows the time left"_s);
        if (journey::wantsReal()) {
            STEP(j.waitFor(u"14:5"_s, 5000, Match::Contains), u"the time left counts down"_s);
        }
        j.shot(u"sleep timer on"_s);
        STEP(j.use(u"Sleep timer: "_s, Match::StartsWith), u"the time left opens the menu again"_s);
        STEP(j.pick(u"Turn the timer off"_s), u"the timer can be turned off"_s);
        STEP(j.waitFor(u"Sleep timer"_s, 3000, Match::Exact), u"the bar shows the plain Sleep timer again"_s);
        // An alarm needs a favourite to wake with.
        if (journey::wantsReal()) {
            STEP(app.favouriteCount() > 0, u"the station added is a favourite"_s);
        }
        if (j.keysOnly()) {
            j.key(Qt::Key_F10);
        } else {
            STEP(j.click(u"Main menu"_s), u"the main menu is at the top"_s);
        }
        STEP(j.pick(u"Wake me with a station..."_s), u"the main menu offers the alarm"_s);
        STEP(j.waitFor(u"Wake me with a station"_s), u"the alarm sheet opens"_s);
        STEP(j.focusFault().isEmpty(), u"the sheet has the keyboard: "_s + j.focusFault());
        STEP(j.use(u"Set alarm"_s), u"the alarm can be set"_s);
        STEP(j.waitFor(u"Alarm set: "_s, 5000, Match::StartsWith), u"a toast says when it wakes"_s);
        j.shot(u"alarm set"_s);
        // Change it: the menu names it now.
        if (j.keysOnly()) {
            j.key(Qt::Key_F10);
        } else {
            j.click(u"Main menu"_s);
        }
        STEP(j.pick(u"Alarm "_s, Match::StartsWith), u"the main menu names the alarm"_s);
        STEP(j.waitFor(u"Save"_s), u"the alarm opens to change"_s);
        STEP(j.use(u"Turn off"_s), u"the alarm can be turned off"_s);
        STEP(j.waitGone(u"Wake me with a station"_s, 3000, Match::Exact), u"the sheet closes"_s);
        if (j.keysOnly()) {
            j.key(Qt::Key_F10);
        } else {
            j.click(u"Main menu"_s);
        }
        STEP(j.waitFor(u"Wake me with a station..."_s), u"the menu no longer names an alarm"_s);
        j.key(Qt::Key_Escape);
        finish(j);
    }

    // 7b. The equalizer: it opens over the bar with the keyboard in it, a band moves with the
    // arrows and the ready-made sound then says Custom, Esc closes it, it opens again as it was
    // left, and Reset puts every band back.
    void equalizer()
    {
        FakeStation fake;
        tune(fake);
        QVERIFY(fake.listen());
        App app(!journey::wantsReal());
        app.settings().setVolume(6);
        Journey j(&app.window(), journey::shotsDir(), name(u"7b-equalizer"_s));
        start(j);
        const QString station = playSomething(j, fake);
        STEP(!station.isEmpty(), u"a station plays"_s);
        STEP(j.use(u"Equalizer"_s), u"the bar has Equalizer"_s);
        STEP(j.waitFor(u"Use the equalizer"_s), u"the equalizer opens"_s);
        STEP(j.focusFault().isEmpty(), u"the equalizer has the keyboard: "_s + j.focusFault());
        auto* on = qobject_cast<QAbstractButton*>(j.find(u"Use the equalizer"_s));
        STEP(on != nullptr, u"the equalizer has its switch"_s);
        if (!on->isChecked()) {
            STEP(j.use(on), u"the equalizer can be turned on"_s);
            STEP(QTest::qWaitFor([on] { return on->isChecked(); }, 2000), u"it shows on"_s);
        }
        QWidget* panel = app.window().findChild<QWidget*>(u"equalizerPanel"_s);
        STEP(panel != nullptr, u"the equalizer is a panel of the window"_s);
        auto* band = panel->findChild<QAbstractSlider*>(u"band0"_s);
        STEP(band != nullptr, u"the panel has its bands"_s);
        const int was = band->value();
        if (j.keysOnly()) {
            STEP(j.tabToWidget(band), u"Tab reaches the lowest band"_s);
            j.key(Qt::Key_Up);
            j.key(Qt::Key_Up);
        } else {
            STEP(j.click(band, QPoint(band->width() / 2, band->height() / 5)), u"a band can be clicked"_s);
        }
        STEP(QTest::qWaitFor([&] { return band->value() > was; }, 2000), u"the band rises"_s);
        auto* presets = panel->findChild<QComboBox*>(u"presets"_s);
        STEP(presets != nullptr && presets->currentText().isEmpty() == (presets->currentIndex() < 0),
             u"the ready-made sound is shown"_s);
        STEP(presets->currentIndex() < 0, u"a band moved by hand makes the sound Custom: "_s + presets->currentText());
        const int moved = band->value();
        j.shot(u"band moved"_s);
        j.key(Qt::Key_Escape);
        STEP(j.waitGone(u"Use the equalizer"_s), u"Esc closes the equalizer"_s);
        STEP(j.focusFault().isEmpty(), u"the keyboard is back: "_s + j.focusFault());
        STEP(j.use(u"Equalizer"_s), u"the equalizer opens again"_s);
        STEP(j.waitFor(u"Use the equalizer"_s), u"it is there"_s);
        panel = app.window().findChild<QWidget*>(u"equalizerPanel"_s);
        band = panel != nullptr ? panel->findChild<QAbstractSlider*>(u"band0"_s) : nullptr;
        STEP(band != nullptr && band->value() == moved, u"the band is where it was left"_s);
        STEP(j.use(u"Reset"_s), u"the equalizer has Reset"_s);
        STEP(QTest::qWaitFor([&] { return band->value() == 0; }, 2000), u"Reset puts the band back to 0"_s);
        STEP(j.focusFault().isEmpty(), u"the keyboard stays in the panel: "_s + j.focusFault());
        STEP(j.use(u"Close"_s), u"the equalizer has Close"_s);
        STEP(j.waitGone(u"Use the equalizer"_s), u"Close closes it"_s);
        finish(j);
    }

    // 8. Settings: theme and text size follow at once; the switches of what is sent.
    void settings()
    {
        App app(!journey::wantsReal());
        Journey j(&app.window(), journey::shotsDir(), name(u"8-settings"_s));
        start(j);
        if (j.keysOnly()) {
            j.keys(QKeySequence(Qt::CTRL | Qt::Key_Comma));
        } else {
            STEP(j.click(u"Main menu"_s), u"the main menu is at the top"_s);
            STEP(j.pick(u"Settings"_s), u"the main menu has Settings"_s);
        }
        STEP(j.waitFor(u"Settings"_s), u"Settings opens"_s);
        STEP(j.focusFault().isEmpty(), u"Settings has the keyboard: "_s + j.focusFault());
        STEP(j.use(u"Appearance"_s), u"Settings has Appearance"_s);
        const tk::ui::Theme was = tk::ui::theme();
        const QString other = was == tk::ui::Theme::Light ? u"Dark"_s : u"Light"_s;
        STEP(j.use(other), u"a theme can be chosen"_s);
        STEP(QTest::qWaitFor([&] { return tk::ui::theme() != was; }, 2000), u"the theme follows at once"_s);
        j.shot(u"theme "_s + other);
        const qreal size = tk::ui::textSize();
        const int font = app.window().font().pointSize();
        STEP(j.use(u"150%"_s), u"a larger text can be chosen"_s);
        STEP(QTest::qWaitFor([&] { return tk::ui::textSize() != size; }, 2000), u"the text size follows at once"_s);
        j.note(u"font %1 pt, now %2 pt"_s.arg(font).arg(app.window().font().pointSize()));
        j.shot(u"text 150%"_s);
        STEP(j.use(u"100%"_s), u"the text size can go back"_s);
        STEP(j.use(u"Stations"_s), u"Settings has Stations"_s);
        STEP(j.scrollTo(u"What Radiobox sends"_s), u"What Radiobox sends is on Stations"_s);
        for (const QString& each : {u"Search the online list too"_s, u"Count my plays in the station list"_s,
                                    u"Get covers for songs"_s, u"Update the list every day"_s}) {
            STEP(j.scrollTo(each), u"the switch is there: "_s + each);
            QWidget* toggle = j.find(each);
            auto* box = qobject_cast<QAbstractButton*>(toggle);
            STEP(box != nullptr && box->isChecked(), u"on at first: "_s + each);
            STEP(j.use(toggle), u"it can be turned off: "_s + each);
            STEP(QTest::qWaitFor([&] { return !box->isChecked(); }, 2000), u"it shows off: "_s + each);
        }
        STEP(j.scrollTo(u"Also sent: "_s, Match::StartsWith), u"what else is sent is said"_s);
        QWidget* also = j.find(u"Also sent: "_s, Match::StartsWith);
        STEP(also != nullptr, u"what else is sent is said"_s);
        STEP(!Journey::wordsOf(also).contains(u"daily"_s), u"it does not speak of a daily update that is off"_s);
        j.shot(u"sends off"_s);
        j.key(Qt::Key_Escape);
        STEP(j.waitGone(u"What Radiobox sends"_s), u"Esc closes Settings"_s);
        STEP(j.focusFault().isEmpty(), u"the keyboard is back: "_s + j.focusFault());
        finish(j);
    }

    // 9. Leaving: closing keeps it in the tray, the tray brings it back, a second start raises
    // it, and Quit quits.
    void leaving()
    {
        App app(!journey::wantsReal());
        Journey j(&app.window(), journey::shotsDir(), name(u"9-leaving"_s));
        start(j);
        ui::Desk& desk = *app.window().desk();
        desk.setTrayAvailable(true);
        STEP(desk.tray() != nullptr, u"the tray is there"_s);
        // Closed as the desktop closes it: by its close button, or from the keyboard with Alt+F4,
        // which the desktop takes and turns into a close.
        if (j.keysOnly()) {
            QTest::keyClick(app.window().windowHandle(), Qt::Key_F4, Qt::AltModifier);
        }
        app.window().close();
        // Its title says what goes on: playing on, or only waiting in the tray.
        STEP(j.waitFor(u"Quit instead"_s), u"closing tells where Radiobox went"_s);
        STEP(j.sees(app.demo() ? u"Radiobox keeps playing"_s : u"Radiobox is in the tray"_s),
             u"the note says whether it plays on"_s);
        STEP(j.focusFault().isEmpty(), u"the note has the keyboard: "_s + j.focusFault());
        j.shot(u"close note"_s);
        STEP(j.sees(u"Quit instead"_s), u"the note offers to quit instead"_s);
        STEP(j.use(u"Close"_s), u"the note can be put away"_s);
        STEP(QTest::qWaitFor([&] { return !app.window().isVisible(); }, 3000), u"the window goes to the tray"_s);
        // The tray's menu.
        QMenu* menu = desk.tray()->menu();
        STEP(menu != nullptr, u"the tray has a menu"_s);
        QAction* open = nullptr;
        QAction* quit = nullptr;
        const auto actions = menu->actions();
        for (QAction* a : actions) {
            if (a->text() == u"Open Radiobox") {
                open = a;
            } else if (a->text() == u"Quit") {
                quit = a;
            }
        }
        STEP(open != nullptr && quit != nullptr, u"the tray's menu has Open Radiobox and Quit"_s);
        open->trigger();
        STEP(QTest::qWaitFor([&] { return app.window().isVisible(); }, 3000), u"Open Radiobox brings the window back"_s);
        // A second start raises the first.
        if (j.keysOnly()) {
            QTest::keyClick(app.window().windowHandle(), Qt::Key_F4, Qt::AltModifier);
        }
        app.window().close();
        STEP(QTest::qWaitFor([&] { return !app.window().isVisible(); }, 3000), u"closed again, without the note"_s);
        const QString key = u"radiobox-journey-%1"_s.arg(QCoreApplication::applicationPid());
        core::SingleInstance first(key);
        QObject::connect(&first, &core::SingleInstance::commandReceived, &desk, [&desk](const QJsonObject& command) {
            if (command.value(u"command"_s).toString() == u"activate") {
                desk.raiseWindow();
            }
        });
        core::SingleInstance second(key);
        STEP(second.isSecondary(), u"a second start finds the first"_s);
        STEP(sendFromASecondStart(second, QJsonObject{{u"command"_s, u"activate"_s}}), u"it asks the first to show"_s);
        STEP(QTest::qWaitFor([&] { return app.window().isVisible(); }, 3000), u"the first window shows"_s);
        // Quit.
        QSignalSpy quits(&desk, &ui::Desk::quitRequested);
        if (j.keysOnly()) {
            // Sent straight to the window: after Quit there is no keyboard left to look for.
            j.note(u"key Ctrl+Q"_s);
            QTest::keyClick(app.window().windowHandle(), Qt::Key_Q, Qt::ControlModifier);
        } else {
            STEP(j.click(u"Main menu"_s), u"the main menu is at the top"_s);
            STEP(j.pick(u"Quit"_s), u"the main menu has Quit"_s);
        }
        STEP(QTest::qWaitFor([&] { return quits.size() == 1; }, 3000), u"Quit quits"_s);
        finish(j);
    }

    // The Tab order of every place, round from the rail and back, into tab-<place>.txt: it must
    // follow the reading order and stop only on parts in sight.
    void tabOrder()
    {
        const QString dir = journey::shotsDir();
        if (dir.isEmpty()) {
            QSKIP("no folder for the lists (RADIOBOX_JOURNEY_SHOTS)");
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
            QSKIP("no folder for the trees (RADIOBOX_JOURNEY_SHOTS)");
        }
        App app(!journey::wantsReal());
        Journey j(&app.window(), dir, name(u"tour"_s));
        const QStringList places{u"Home"_s,       u"Browse"_s,      u"Favourites"_s,
                                 u"History"_s,    u"Recordings"_s,  u"Now-playing"_s};
        for (int place = 0; place < places.size(); ++place) {
            app.window().openPlace(place);
            QTest::qWait(300);
            j.shot(places.at(place));
            QFile out(QDir(dir).filePath(u"a11y-"_s + places.at(place).toLower() + u".txt"_s));
            QVERIFY(out.open(QIODevice::WriteOnly | QIODevice::Text));
            out.write(Journey::accessibleTree(&app.window()).toUtf8());
        }
        // Settings, a sheet over the window.
        app.window().openSettings();
        QTest::qWait(300);
        j.shot(u"Settings"_s);
        QFile settings(QDir(dir).filePath(u"a11y-settings.txt"_s));
        QVERIFY(settings.open(QIODevice::WriteOnly | QIODevice::Text));
        settings.write(Journey::accessibleTree(&app.window()).toUtf8());
        j.writeLog();
    }
};

int main(int argc, char* argv[])
{
    // A throwaway home: nothing of the user's is read or written.
    QTemporaryDir home;
    const QString root = qEnvironmentVariable("RADIOBOX_JOURNEY_HOME", home.path());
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

    // Qt's own file boxes, which the journeys find and fill: Windows' native ones are not widgets
    // and wait for a person, offscreen too.
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(u"ktechpit"_s);
    QCoreApplication::setOrganizationDomain(u"ktechpit.com"_s);
    QCoreApplication::setApplicationName(core::applicationNameFor(u"radiobox"_s, u"journey"_s));
    if (!core::paths::ensure()) {
        return 2;
    }
    const QString catalogue = qEnvironmentVariable("RADIOBOX_JOURNEY_CATALOGUE");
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
