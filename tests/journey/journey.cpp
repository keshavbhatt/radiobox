#include "journey.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QAccessible>
#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QComboBox>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTest>
#include <QTextDocumentFragment>
#include <QTimer>
#include <QWheelEvent>
#include <QWindow>

using namespace Qt::StringLiterals;

namespace journey {

namespace {

QString plain(QString text)
{
    if (text.contains(u'<')) {
        text = QTextDocumentFragment::fromHtml(text).toPlainText();
    }
    text.remove(u'&');
    return text.simplified();
}

bool matches(const QString& have, const QString& want, Match match)
{
    if (have.isEmpty()) {
        return false;
    }
    switch (match) {
    case Match::Exact:
        return have.compare(want, Qt::CaseInsensitive) == 0;
    case Match::StartsWith:
        return have.startsWith(want, Qt::CaseInsensitive);
    case Match::Contains:
        return have.contains(want, Qt::CaseInsensitive);
    }
    return false;
}

QStringList allWords(const QWidget* w)
{
    QStringList out;
    const QString own = Journey::wordsOf(w);
    if (!own.isEmpty()) {
        out << own;
    }
    const QString name = Journey::nameOf(w);
    if (!name.isEmpty() && name != own) {
        out << name;
    }
    return out;
}

QList<QWidget*> visibleTops()
{
    QList<QWidget*> tops;
    const auto all = QApplication::topLevelWidgets();
    for (QWidget* top : all) {
        if (top->isVisible()) {
            tops << top;
        }
    }
    return tops;
}

QString roleName(QAccessible::Role role)
{
    switch (role) {
    case QAccessible::Button:
        return u"button"_s;
    case QAccessible::CheckBox:
        return u"check box"_s;
    case QAccessible::RadioButton:
        return u"radio button"_s;
    case QAccessible::StaticText:
        return u"text"_s;
    case QAccessible::EditableText:
        return u"field"_s;
    case QAccessible::ComboBox:
        return u"drop-down"_s;
    case QAccessible::Slider:
        return u"slider"_s;
    case QAccessible::List:
        return u"list"_s;
    case QAccessible::ListItem:
        return u"list item"_s;
    case QAccessible::PageTab:
        return u"tab"_s;
    case QAccessible::Grouping:
        return u"group"_s;
    case QAccessible::ScrollBar:
        return u"scroll bar"_s;
    case QAccessible::Client:
        return u"pane"_s;
    case QAccessible::Window:
        return u"window"_s;
    case QAccessible::Dialog:
        return u"dialog"_s;
    case QAccessible::MenuItem:
        return u"menu item"_s;
    case QAccessible::PopupMenu:
        return u"menu"_s;
    case QAccessible::ProgressBar:
        return u"progress"_s;
    case QAccessible::Graphic:
        return u"picture"_s;
    case QAccessible::Link:
        return u"link"_s;
    case QAccessible::ToolBar:
        return u"tool bar"_s;
    case QAccessible::Separator:
        return u"separator"_s;
    case QAccessible::Pane:
        return u"pane"_s;
    case QAccessible::ButtonMenu:
        return u"menu button"_s;
    case QAccessible::ButtonDropDown:
        return u"drop-down button"_s;
    case QAccessible::Table:
        return u"table"_s;
    case QAccessible::Cell:
        return u"cell"_s;
    case QAccessible::Notification:
        return u"notification"_s;
    case QAccessible::Section:
        return u"section"_s;
    case QAccessible::Heading:
        return u"heading"_s;
    default:
        return u"role %1"_s.arg(static_cast<int>(role));
    }
}

void dumpTree(QAccessibleInterface* node, int depth, QStringList& lines)
{
    if (node == nullptr || !node->isValid() || depth > 40) {
        return;
    }
    const QAccessible::State state = node->state();
    if (state.invisible || state.offscreen) {
        return;
    }
    QString line = QString(depth * 2, u' ') + roleName(node->role());
    const QString name = node->text(QAccessible::Name).simplified();
    const QString desc = node->text(QAccessible::Description).simplified();
    const QString value = node->text(QAccessible::Value).simplified();
    line += name.isEmpty() ? u" (no name)"_s : u" \""_s + name + u'"';
    if (!value.isEmpty() && value != name) {
        line += u" value \""_s + value + u'"';
    }
    if (!desc.isEmpty() && desc != name) {
        line += u" - "_s + desc;
    }
    QStringList flags;
    if (state.disabled) {
        flags << u"greyed"_s;
    }
    if (state.focused) {
        flags << u"has the keyboard"_s;
    }
    if (state.checkable) {
        flags << (state.checked ? u"on"_s : u"off"_s);
    }
    if (state.pressed) {
        flags << u"pressed"_s;
    }
    if (state.expandable) {
        flags << (state.expanded ? u"open"_s : u"closed"_s);
    }
    if (state.focusable) {
        flags << u"focusable"_s;
    }
    if (!flags.isEmpty()) {
        line += u" ["_s + flags.join(u", "_s) + u']';
    }
    lines << line;
    for (int i = 0; i < node->childCount(); ++i) {
        dumpTree(node->child(i), depth + 1, lines);
    }
}

} // namespace

Journey::Journey(QWidget* window, const QString& dir, const QString& name)
    : m_window(window)
{
    if (!dir.isEmpty()) {
        m_dir = QDir(dir);
        m_dir.mkpath(name);
        m_dir.cd(name);
        const auto old = m_dir.entryList({u"*.png"_s, u"*.txt"_s}, QDir::Files);
        for (const QString& file : old) {
            m_dir.remove(file);
        }
        m_saving = true;
    }
}

QString Journey::wordsOf(const QWidget* w)
{
    if (const auto* button = qobject_cast<const QAbstractButton*>(w)) {
        return plain(button->text());
    }
    if (const auto* label = qobject_cast<const QLabel*>(w)) {
        return plain(label->text());
    }
    if (const auto* field = qobject_cast<const QLineEdit*>(w)) {
        return field->text().isEmpty() ? field->placeholderText() : field->text();
    }
    if (const auto* combo = qobject_cast<const QComboBox*>(w)) {
        return combo->currentText();
    }
    if (const auto* area = qobject_cast<const QPlainTextEdit*>(w)) {
        return area->toPlainText().isEmpty() ? area->placeholderText() : area->toPlainText().simplified();
    }
    return {};
}

QString Journey::nameOf(const QWidget* w)
{
    if (w == nullptr) {
        return u"(nothing)"_s;
    }
    QAccessibleInterface* face = QAccessible::queryAccessibleInterface(const_cast<QWidget*>(w));
    if (face == nullptr) {
        return w->accessibleName();
    }
    return face->text(QAccessible::Name).simplified();
}

QString Journey::stackingOf(const QWidget* a, const QWidget* b)
{
    // The two holders that are siblings, and their places in their parent's stack.
    for (const QWidget* x = a; x != nullptr; x = x->parentWidget()) {
        for (const QWidget* y = b; y != nullptr; y = y->parentWidget()) {
            if (x != y && x->parentWidget() != nullptr && x->parentWidget() == y->parentWidget()) {
                const QObjectList& kids = x->parentWidget()->children();
                return u"; in %1: %2 at %3, %4 at %5 of %6"_s.arg(QString::fromLatin1(x->parentWidget()->metaObject()->className()),
                                                               x->objectName())
                    .arg(kids.indexOf(const_cast<QWidget*>(x)))
                    .arg(y->objectName())
                    .arg(kids.indexOf(const_cast<QWidget*>(y)))
                    .arg(kids.size());
            }
        }
    }
    return {};
}

QString Journey::chainOf(const QWidget* w)
{
    QStringList chain;
    for (; w != nullptr; w = w->parentWidget()) {
        chain.append(QString::fromLatin1(w->metaObject()->className()) + u'#' + w->objectName() + u'(' + nameOf(w) +
                     u')');
    }
    return chain.join(u" < "_s);
}

bool Journey::shown(const QWidget* w)
{
    if (w == nullptr || !w->isVisible() || w->visibleRegion().isEmpty()) {
        return false;
    }
    // Uncovered: what is under its middle is the widget or a part of it.
    QWidget* top = w->window();
    const QRect box = w->visibleRegion().boundingRect();
    const QPoint middle = w->mapTo(top, box.center());
    QWidget* under = top->childAt(middle);
    if (under == nullptr) {
        return w == top;
    }
    if (under == w || w->isAncestorOf(under) || under->focusProxy() == w) {
        return true;
    }
    // A glyph the pointer goes through (a grip, an icon) shows when what holds it is on top.
    for (const QWidget* up = w; up != nullptr && up->testAttribute(Qt::WA_TransparentForMouseEvents);
         up = up->parentWidget()) {
        if (up->parentWidget() == under || (up->parentWidget() != nullptr && up->parentWidget()->isAncestorOf(under))) {
            return true;
        }
    }
    return false;
}

QList<QWidget*> Journey::findAll(const QString& words, Match match) const
{
    QList<QWidget*> found;
    const auto tops = visibleTops();
    // Popups and later windows first: they are on top.
    for (auto it = tops.rbegin(); it != tops.rend(); ++it) {
        QList<QWidget*> all = (*it)->findChildren<QWidget*>();
        all.prepend(*it);
        for (QWidget* w : std::as_const(all)) {
            if (!shown(w)) {
                continue;
            }
            const QStringList have = allWords(w);
            if (std::any_of(have.begin(), have.end(), [&](const QString& h) { return matches(h, words, match); })) {
                found << w;
            }
        }
    }
    return found;
}

bool Journey::scrollTo(const QString& words, Match match)
{
    if (find(words, match) != nullptr) {
        return true;
    }
    // Further down a page: what says it is there but out of sight, in the area that scrolls.
    QAbstractScrollArea* area = nullptr;
    const auto tops = visibleTops();
    for (QWidget* top : tops) {
        const auto all = top->findChildren<QWidget*>();
        for (QWidget* w : all) {
            const QStringList have = allWords(w);
            if (!w->isVisible() || std::none_of(have.begin(), have.end(), [&](const QString& h) { return matches(h, words, match); })) {
                continue;
            }
            for (QWidget* up = w->parentWidget(); up != nullptr && area == nullptr; up = up->parentWidget()) {
                area = qobject_cast<QAbstractScrollArea*>(up);
            }
        }
    }
    if (area == nullptr) {
        // A list that makes only the rows in sight: roll the page in the middle of the window.
        for (QWidget* up = m_window->childAt(m_window->rect().center()); up != nullptr && area == nullptr;
             up = up->parentWidget()) {
            area = qobject_cast<QAbstractScrollArea*>(up);
        }
    }
    if (area == nullptr) {
        note(u"nothing says \""_s + words + u"\" further down"_s);
        return false;
    }
    QWidget* port = area->viewport();
    const QPoint middle = port->rect().center();
    // Down first; at the end, back up, as a person who rolled past it.
    for (const int notch : {-120, 120}) {
        int was = -1;
        for (int i = 0; i < 40 && find(words, match) == nullptr && area->verticalScrollBar()->value() != was; ++i) {
            was = area->verticalScrollBar()->value();
            // A notch of the wheel, as a person rolls it.
            QWheelEvent wheel(QPointF(middle), QPointF(port->mapToGlobal(middle)), QPoint(), QPoint(0, notch),
                              Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(port, &wheel);
            settle();
        }
    }
    shot(u"scroll to " + words);
    return find(words, match) != nullptr;
}

QWidget* Journey::find(const QString& words, Match match) const
{
    const QList<QWidget*> all = findAll(words, match);
    // A clickable part rather than a label inside it.
    for (QWidget* w : all) {
        if (w->focusPolicy() != Qt::NoFocus || qobject_cast<QAbstractButton*>(w) != nullptr) {
            return w;
        }
    }
    return all.isEmpty() ? nullptr : all.first();
}

namespace {

// A list inside a menu (a long list of choices with a field to narrow it): the row saying `words`.
std::pair<QAbstractItemView*, QModelIndex> listItem(const QMenu* open, const QString& words, Match match)
{
    const auto views = open->findChildren<QAbstractItemView*>();
    for (QAbstractItemView* view : views) {
        if (!view->isVisible() || view->model() == nullptr) {
            continue;
        }
        const QAbstractItemModel* model = view->model();
        for (int row = 0; row < model->rowCount(view->rootIndex()); ++row) {
            const QModelIndex index = model->index(row, 0, view->rootIndex());
            if (matches(plain(index.data().toString()), words, match)) {
                return {view, index};
            }
        }
    }
    return {nullptr, {}};
}

} // namespace

QWidget* Journey::findIn(const QWidget* scope, const QString& words, Match match)
{
    if (scope == nullptr) {
        return nullptr;
    }
    const auto all = scope->findChildren<QWidget*>();
    for (QWidget* w : all) {
        if (!shown(w)) {
            continue;
        }
        const QStringList have = allWords(w);
        if (std::any_of(have.begin(), have.end(), [&](const QString& h) { return matches(h, words, match); })) {
            return w;
        }
    }
    // A glyph with no words but its tooltip, as a person hovering it reads it.
    for (QWidget* w : all) {
        if (shown(w) && matches(plain(w->toolTip()), words, match)) {
            return w;
        }
    }
    return nullptr;
}

QMenu* Journey::menu() const
{
    return qobject_cast<QMenu*>(QApplication::activePopupWidget());
}

bool Journey::sees(const QString& words, Match match) const
{
    if (!findAll(words, match).isEmpty()) {
        return true;
    }
    if (QMenu* open = menu()) {
        const auto actions = open->actions();
        return std::any_of(actions.begin(), actions.end(), [&](const QAction* a) {
            return a->isVisible() && matches(plain(a->text()), words, match);
        });
    }
    return false;
}

bool Journey::waitFor(const QString& words, int ms, Match match) const
{
    return QTest::qWaitFor([&] { return sees(words, match); }, QDeadlineTimer(ms));
}

bool Journey::waitGone(const QString& words, int ms, Match match) const
{
    return QTest::qWaitFor([&] { return !sees(words, match); }, QDeadlineTimer(ms));
}

QString Journey::screenText() const
{
    QStringList out;
    const auto tops = visibleTops();
    for (QWidget* top : tops) {
        const auto all = top->findChildren<QWidget*>();
        for (const QWidget* w : all) {
            if (shown(w)) {
                const QStringList have = allWords(w);
                if (!have.isEmpty()) {
                    out << have.join(u" / "_s);
                }
            }
        }
    }
    if (QMenu* open = menu()) {
        const auto actions = open->actions();
        for (const QAction* a : actions) {
            if (a->isVisible() && !a->isSeparator()) {
                out << u"menu: "_s + plain(a->text());
            }
        }
    }
    out.removeDuplicates();
    return out.join(u" | "_s);
}

void Journey::settle() const
{
    for (int i = 0; i < 3; ++i) {
        QCoreApplication::sendPostedEvents();
        QCoreApplication::processEvents();
    }
}

bool Journey::click(const QString& words, Match match)
{
    QWidget* w = find(words, match);
    if (w == nullptr) {
        note(u"cannot find \""_s + words + u"\" on: "_s + screenText());
        return false;
    }
    m_trail << u"click \""_s + words + u'"';
    const bool done = click(w);
    shot(u"click " + words);
    return done;
}

namespace {

// The pointer goes through the window, as the desktop's does: Qt finds what is under it, so a
// part covered by another is not reached by clicking where it is drawn.
QWindow* windowOf(const QWidget* w)
{
    return w->window()->windowHandle();
}

QPoint inWindow(const QWidget* w, const QPoint& at)
{
    return w->mapTo(w->window(), at);
}

} // namespace

bool Journey::click(QWidget* w, const QPoint& at, Qt::MouseButton button)
{
    if (w == nullptr || !w->isEnabled()) {
        note(u"cannot click a greyed or missing part: "_s + (w != nullptr ? nameOf(w) : u"none"_s));
        return false;
    }
    const QPoint where = at.isNull() ? w->visibleRegion().boundingRect().center() : at;
    QWindow* window = windowOf(w);
    const QPoint point = inWindow(w, where);
    QTest::mouseMove(window, point);
    settle();
    QPointer<QWindow> guard(window);
    QTest::mousePress(window, button, {}, point);
    if (guard) {
        QTest::mouseRelease(window, button, {}, point);
    }
    settle();
    return true;
}

bool Journey::rightClick(QWidget* w)
{
    const bool done = click(w, {}, Qt::RightButton);
    if (done && w != nullptr) {
        // A right press asks for the menu as the desktop would.
        QContextMenuEvent event(QContextMenuEvent::Mouse, w->rect().center(), w->mapToGlobal(w->rect().center()));
        if (menu() == nullptr) {
            QApplication::sendEvent(w, &event);
        }
        settle();
    }
    return done;
}

bool Journey::doubleClick(QWidget* w)
{
    if (w == nullptr) {
        return false;
    }
    const QPoint point = inWindow(w, w->rect().center());
    QTest::mouseMove(windowOf(w), point);
    QTest::mouseDClick(windowOf(w), Qt::LeftButton, {}, point);
    settle();
    return true;
}

bool Journey::hover(QWidget* w)
{
    if (w == nullptr) {
        return false;
    }
    QTest::mouseMove(windowOf(w), inWindow(w, w->visibleRegion().boundingRect().center()));
    settle();
    return true;
}

bool Journey::choose(const QString& words, Match match)
{
    QMenu* open = menu();
    if (open == nullptr) {
        note(u"no menu open to choose \""_s + words + u'"');
        return false;
    }
    const auto actions = open->actions();
    for (QAction* a : actions) {
        if (a->isVisible() && !a->isSeparator() && matches(plain(a->text()), words, match)) {
            if (!a->isEnabled()) {
                note(u"menu entry greyed: "_s + words);
                return false;
            }
            const QPoint at = open->actionGeometry(a).center();
            QTest::mouseMove(windowOf(open), inWindow(open, at));
            settle();
            m_trail << u"choose \""_s + words + u'"';
            QTest::mouseClick(windowOf(open), Qt::LeftButton, {}, inWindow(open, at));
            settle();
            shot(u"choose " + words);
            return true;
        }
    }
    if (auto [view, index] = listItem(open, words, match); view != nullptr) {
        view->scrollTo(index);
        settle();
        const QPoint at = view->visualRect(index).center();
        QTest::mouseMove(windowOf(view), inWindow(view->viewport(), at));
        settle();
        m_trail << u"choose \""_s + words + u"\" in the list"_s;
        QTest::mouseClick(windowOf(view), Qt::LeftButton, {}, inWindow(view->viewport(), at));
        settle();
        shot(u"choose " + words);
        return true;
    }
    note(u"menu has no \""_s + words + u"\": "_s + screenText());
    return false;
}

bool Journey::drag(QWidget* from, QWidget* to, const QPoint& toAt)
{
    if (from == nullptr || to == nullptr) {
        return false;
    }
    const QPoint start = from->rect().center();
    QWindow* window = windowOf(from);
    const QPoint begin = inWindow(from, start);
    QTest::mouseMove(window, begin);
    QTest::mousePress(window, Qt::LeftButton, {}, begin);
    const QPoint end = inWindow(to, toAt.isNull() ? to->rect().center() : toAt);
    // A drag may run the desktop's drag loop, which holds on to the pointer until the button is
    // let go: the hand keeps moving from a timer, inside that loop.
    auto released = std::make_shared<bool>(false);
    for (int i = 1; i <= 10; ++i) {
        QTimer::singleShot(30 * i, m_window, [window, point = begin + (end - begin) * i / 10] {
            QTest::mouseMove(window, point);
        });
    }
    QTimer::singleShot(30 * 12, m_window, [window, end, released] {
        QTest::mouseRelease(window, Qt::LeftButton, {}, end);
        *released = true;
    });
    if (!QTest::qWaitFor([released] { return *released; }, 5000)) {
        note(u"the drag never ended"_s);
        return false;
    }
    settle();
    return true;
}

QWindow* Journey::keyWindow() const
{
    if (QWidget* popup = QApplication::activePopupWidget()) {
        return popup->windowHandle();
    }
    if (QWidget* active = QApplication::activeWindow()) {
        return active->windowHandle();
    }
    return m_window->window()->windowHandle();
}

void Journey::press(int key, Qt::KeyboardModifiers modifiers, const QString& text)
{
    // Through the window, as the desktop delivers keys: shortcuts, the menu key and focus moves
    // all take their usual way.
    QWindow* window = keyWindow();
    const auto k = static_cast<Qt::Key>(key);
    QTest::sendKeyEvent(QTest::Press, window, k, text, modifiers);
    if (QWindow* now = keyWindow(); now == window) {
        QTest::sendKeyEvent(QTest::Release, window, k, text, modifiers);
    }
    settle();
}

void Journey::type(const QString& text)
{
    m_trail << u"type \""_s + text + u'"';
    for (const QChar c : text) {
        const QChar upper = c.toUpper();
        const bool plainKey = upper.unicode() < 128 && (upper.isLetterOrNumber() || upper == u' ');
        const int key = plainKey ? static_cast<int>(upper.unicode()) : static_cast<int>(Qt::Key_unknown);
        press(key, c.isUpper() ? Qt::ShiftModifier : Qt::NoModifier, QString(c));
    }
    shot(u"type " + text);
}

void Journey::key(int key, Qt::KeyboardModifiers modifiers)
{
    const QString name = QKeySequence(QKeyCombination(modifiers, static_cast<Qt::Key>(key))).toString();
    m_trail << u"key "_s + name;
    QString text;
    if (key == Qt::Key_Return || key == Qt::Key_Enter) {
        text = u"\r"_s;
    } else if (key == Qt::Key_Space) {
        text = u" "_s;
    } else if (key == Qt::Key_Tab) {
        text = u"\t"_s;
    }
    press(key, modifiers, text);
    checkFocus();
    shot(u"key " + name);
}

void Journey::keys(const QKeySequence& sequence)
{
    for (uint i = 0; i < static_cast<uint>(sequence.count()); ++i) {
        const QKeyCombination combo = sequence[i];
        key(combo.key(), combo.keyboardModifiers());
    }
}

QString Journey::focusName() const
{
    QWidget* focus = QApplication::focusWidget();
    if (focus == nullptr) {
        return u"(nothing)"_s;
    }
    const QStringList words = allWords(focus);
    const QString type = QString::fromLatin1(focus->metaObject()->className());
    return words.isEmpty() ? QString(u"(unnamed "_s + type + u')') : QString(words.join(u" / "_s) + u" ["_s + type + u']');
}

QString Journey::focusFault() const
{
    // In the tray, the window has no keyboard to give.
    if (const QWidget* window = m_window.data();
        QApplication::activePopupWidget() != nullptr || window == nullptr || !window->isVisible()) {
        return {};
    }
    QWidget* focus = QApplication::focusWidget();
    if (focus == nullptr) {
        return u"the keyboard is nowhere"_s;
    }
    if (!focus->isEnabled()) {
        return u"the keyboard is on a greyed part: "_s + focusName();
    }
    if (!focus->isVisible() || focus->visibleRegion().isEmpty()) {
        return u"the keyboard is on a part out of sight: "_s + focusName();
    }
    if (!shown(focus)) {
        QWidget* top = focus->window();
        const QWidget* under =
            top->childAt(focus->mapTo(top, focus->visibleRegion().boundingRect().center()));
        return u"the keyboard is on a covered part: "_s + focusName() + u", under "_s +
               (under != nullptr ? chainOf(under) : u"nothing"_s) + stackingOf(focus, under);
    }
    // Fields and lists show their own focus; everything else takes the ring.
    const bool ownFocus = qobject_cast<QLineEdit*>(focus) != nullptr || qobject_cast<QComboBox*>(focus) != nullptr ||
                          qobject_cast<QAbstractScrollArea*>(focus) != nullptr ||
                          qobject_cast<QPlainTextEdit*>(focus) != nullptr || focus->property("noFocusRing").toBool();
    // A ring shows only after a key moved the keyboard: the pointer's user is not shown one.
    if (ownFocus || !m_keysOnly) {
        return {};
    }
    const QRect box(focus->mapTo(focus->window(), QPoint(0, 0)), focus->size());
    const auto rings = focus->window()->findChildren<QWidget*>(u"focusRing"_s);
    const bool ringed = std::any_of(rings.begin(), rings.end(), [&](const QWidget* ring) {
        return ring->isVisible() && QRect(ring->mapTo(focus->window(), QPoint(0, 0)), ring->size()).intersects(box);
    });
    return ringed ? QString() : u"no ring shows where the keyboard is: "_s + focusName();
}

void Journey::checkFocus()
{
    // A desktop box (Save as) gone, the desktop makes the window active again; offscreen nothing
    // does, so do what it does before asking where the keyboard is.
    // So too when the window comes back from the tray: the desktop activates it and Qt gives the
    // keyboard back to the part that had it.
    if (QWidget* window = m_window.data(); window != nullptr && QApplication::focusWidget() == nullptr &&
                                           window->isVisible() && QGuiApplication::platformName() == u"offscreen") {
        window->activateWindow();
        (void)QTest::qWaitForWindowActive(window, 1000);
        if (QWidget* had = window->focusWidget(); QApplication::focusWidget() == nullptr && had != nullptr) {
            had->setFocus(Qt::ActiveWindowFocusReason);
        }
    }
    const QString fault = focusFault();
    if (!fault.isEmpty()) {
        const QString line = u"after \""_s + (m_trail.isEmpty() ? QString() : m_trail.last()) + u"\" (picture %1): "_s.arg(m_step) + fault;
        m_focusFaults << line;
        note(line);
    }
}

bool Journey::tabTo(const QString& words, Match match, bool backwards, int limit)
{
    if (QWidget* target = find(words, match); target != nullptr && target->focusPolicy() != Qt::NoFocus) {
        if (tabToWidget(target, backwards, limit)) {
            shot(u"tab to " + words);
            return true;
        }
    }
    for (int i = 0; i < limit; ++i) {
        QWidget* focus = QApplication::focusWidget();
        if (focus != nullptr) {
            const QStringList have = allWords(focus);
            if (std::any_of(have.begin(), have.end(), [&](const QString& h) { return matches(h, words, match); })) {
                shot(u"tab to " + words);
                return true;
            }
        }
        press(backwards ? Qt::Key_Backtab : Qt::Key_Tab, backwards ? Qt::ShiftModifier : Qt::NoModifier);
        m_trail << (backwards ? u"shift+tab -> "_s : u"tab -> "_s) + focusName();
        checkFocus();
    }
    note(u"Tab never reached \""_s + words + u'"');
    shot(u"tab never reached " + words);
    return false;
}

QStringList Journey::tabRound(int count, bool backwards)
{
    QStringList stops;
    for (int i = 0; i < count; ++i) {
        press(backwards ? Qt::Key_Backtab : Qt::Key_Tab, backwards ? Qt::ShiftModifier : Qt::NoModifier);
        stops << focusName();
        m_trail << (backwards ? u"shift+tab -> "_s : u"tab -> "_s) + stops.last();
        checkFocus();
    }
    return stops;
}

bool Journey::tabToWidget(QWidget* widget, bool backwards, int limit)
{
    // As a person does: on with Tab, and back with Shift+Tab when it is behind. The part may be
    // made anew while the keys go (the folders after a move), so it is held by a guard.
    const QPointer<QWidget> guard(widget);
    if (tabToWidgetOneWay(guard, backwards, limit) || tabToWidgetOneWay(guard, !backwards, 2 * limit)) {
        return true;
    }
    note(u"Tab never reached "_s + (guard != nullptr ? nameOf(guard) : u"(gone)"_s));
    return false;
}

bool Journey::tabToWidgetOneWay(const QPointer<QWidget>& widget, bool backwards, int limit)
{
    for (int i = 0; i < limit && widget != nullptr; ++i) {
        QWidget* focus = QApplication::focusWidget();
        if (focus == widget || (focus != nullptr && focus->focusProxy() == widget)) {
            return true;
        }
        press(backwards ? Qt::Key_Backtab : Qt::Key_Tab, backwards ? Qt::ShiftModifier : Qt::NoModifier);
        m_trail << (backwards ? u"shift+tab -> "_s : u"tab -> "_s) + focusName();
        checkFocus();
    }
    return false;
}

bool Journey::use(const QString& words, Match match)
{
    if (!m_keysOnly) {
        return click(words, match);
    }
    QWidget* target = find(words, match);
    auto* member = qobject_cast<QAbstractButton*>(target);
    QButtonGroup* group = member != nullptr ? member->group() : nullptr;
    if (group != nullptr && group->exclusive() && !member->isChecked()) {
        // One of a group (the rail, a segment) is one Tab stop: Tab to the chosen one, or the
        // first when none is chosen, then the arrows.
        // With none chosen, Qt keeps the one last used as the stop.
        QAbstractButton* stop = group->checkedButton();
        const auto buttons = group->buttons();
        for (QAbstractButton* each : buttons) {
            if (stop == nullptr && shown(each) && (each->focusPolicy() & Qt::TabFocus) != 0) {
                stop = each;
            }
        }
        for (QAbstractButton* each : buttons) {
            if (stop == nullptr && shown(each)) {
                stop = each;
            }
        }
        const QPointer<QAbstractButton> held(member);
        if (stop == nullptr || !tabToWidget(stop) || held == nullptr) {
            // Made anew on the way (the folders after a move): look again.
            if (held == nullptr && m_lookedAgain < 3) {
                ++m_lookedAgain;
                const bool used = use(words, match);
                m_lookedAgain = 0;
                return used;
            }
            note(u"the group of \""_s + words + u"\" is never reached"_s);
            return false;
        }
        // The arrow that points at it from the chosen one, as Qt moves among a group's buttons.
        const QPoint from = stop->mapToGlobal(stop->rect().center());
        const QPoint to = member->mapToGlobal(member->rect().center());
        const bool across = std::abs(to.x() - from.x()) > std::abs(to.y() - from.y());
        const Qt::Key arrow = across ? (to.x() > from.x() ? Qt::Key_Right : Qt::Key_Left)
                                     : (to.y() > from.y() ? Qt::Key_Down : Qt::Key_Up);
        for (int i = 0; i < buttons.size() && QApplication::focusWidget() != member; ++i) {
            key(arrow);
        }
        if (QApplication::focusWidget() != member) {
            note(u"the arrows never reach \""_s + words + u'"');
            return false;
        }
        if (!member->isChecked()) {
            key(Qt::Key_Space);
        }
        return true;
    }
    if (!tabTo(words, match)) {
        return false;
    }
    QWidget* focus = QApplication::focusWidget();
    const bool button = qobject_cast<QAbstractButton*>(focus) != nullptr || qobject_cast<QComboBox*>(focus) != nullptr;
    key(button ? Qt::Key_Space : Qt::Key_Return);
    return true;
}

bool Journey::use(QWidget* widget)
{
    if (widget == nullptr) {
        note(u"nothing there to use"_s);
        return false;
    }
    if (!m_keysOnly) {
        m_trail << u"click "_s + nameOf(widget);
        const bool done = click(widget);
        shot(u"click " + nameOf(widget));
        return done;
    }
    if (!tabToWidget(widget)) {
        shot(u"tab never reached " + nameOf(widget));
        return false;
    }
    key(qobject_cast<QAbstractButton*>(widget) != nullptr || qobject_cast<QComboBox*>(widget) != nullptr
            ? Qt::Key_Space
            : Qt::Key_Return);
    return true;
}

bool Journey::pick(const QString& words, Match match)
{
    if (!m_keysOnly) {
        return choose(words, match);
    }
    QMenu* open = menu();
    if (open == nullptr) {
        note(u"no menu open to pick \""_s + words + u'"');
        return false;
    }
    if (auto [view, index] = listItem(open, words, match); view != nullptr) {
        // Down from the field into the list, then down to the row.
        for (int i = 0; i < 400 && view->currentIndex() != index; ++i) {
            press(Qt::Key_Down, Qt::NoModifier);
            if (menu() == nullptr) {
                break;
            }
        }
        if (view->currentIndex() != index) {
            note(u"the arrows never reach \""_s + words + u"\" in the list"_s);
            return false;
        }
        m_trail << u"arrows to \""_s + words + u"\" in the list"_s;
        key(Qt::Key_Return);
        return true;
    }
    const int count = static_cast<int>(open->actions().size());
    for (int i = 0; i <= count + 1; ++i) {
        QAction* active = open->activeAction();
        if (active != nullptr && matches(plain(active->text()), words, match)) {
            m_trail << u"arrows to \""_s + words + u'"';
            key(Qt::Key_Return);
            return true;
        }
        press(Qt::Key_Down, Qt::NoModifier);
    }
    note(u"the arrows never reach \""_s + words + u"\" in the menu: "_s + screenText());
    return false;
}

bool Journey::menuOf(QWidget* widget)
{
    if (!m_keysOnly) {
        m_trail << u"right click "_s + nameOf(widget);
        const bool done = rightClick(widget);
        shot(u"menu of " + nameOf(widget));
        return done && menu() != nullptr;
    }
    if (!tabToWidget(widget)) {
        return false;
    }
    key(Qt::Key_Menu);
    if (menu() == nullptr) {
        note(u"the Menu key opens no menu on "_s + nameOf(widget));
        key(Qt::Key_F10, Qt::ShiftModifier);
    }
    if (menu() == nullptr) {
        note(u"Shift+F10 opens no menu on "_s + nameOf(widget));
        if (QWidget* more = findIn(widget, u"More"_s); more != nullptr || (more = [widget] {
                const auto all = widget->findChildren<QWidget*>();
                for (QWidget* w : all) {
                    if (nameOf(w) == u"More") {
                        return w;
                    }
                }
                return static_cast<QWidget*>(nullptr);
            }()) != nullptr) {
            if (tabToWidget(more)) {
                key(Qt::Key_Space);
            }
        }
    }
    return menu() != nullptr;
}

void Journey::shot(const QString& step)
{
    ++m_step;
    if (!m_saving || m_window == nullptr) {
        return;
    }
    settle();
    QPixmap picture = m_window->grab();
    {
        QPainter p(&picture);
        // Menus and other popups are windows of their own: drawn where they stand.
        const auto tops = visibleTops();
        for (QWidget* top : tops) {
            if (top != m_window && (top->windowFlags() & Qt::Popup) == Qt::Popup) {
                p.drawPixmap(top->mapToGlobal(QPoint(0, 0)) - m_window->mapToGlobal(QPoint(0, 0)), top->grab());
            }
        }
    }
    QString file = step;
    file.replace(QRegularExpression(u"[^A-Za-z0-9]+"_s), u"-"_s);
    picture.save(m_dir.filePath(u"%1-%2.png"_s.arg(m_step, 2, 10, QChar(u'0')).arg(file.left(48))));
}

void Journey::note(const QString& line)
{
    m_notes << line;
}

QString Journey::accessibleTree(QWidget* root)
{
    QStringList lines;
    dumpTree(QAccessible::queryAccessibleInterface(root), 0, lines);
    return lines.join(u'\n') + u'\n';
}

void Journey::writeLog() const
{
    if (!m_saving) {
        return;
    }
    QFile file(m_dir.filePath(u"log.txt"_s));
    if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        file.write(u"Steps\n"_s.toUtf8());
        for (const QString& line : m_trail) {
            file.write((u"  "_s + line + u'\n').toUtf8());
        }
        file.write(u"\nNotes\n"_s.toUtf8());
        for (const QString& line : m_notes) {
            file.write((u"  "_s + line + u'\n').toUtf8());
        }
    }
}

} // namespace journey
