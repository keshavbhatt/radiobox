#pragma once

// A person at the window, for journey tests: finds what to use by what it says (its words or the
// name a screen reader reads), moves the pointer there and clicks, types with key presses, waits
// for what shows, and keeps a numbered picture after every step. It never reaches for an object
// name or a member: what a person cannot find, it cannot use.

#include <QDir>
#include <QKeySequence>
#include <QPoint>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <functional>

class QAccessibleInterface;
class QMenu;
class QWindow;
class QWidget;

namespace journey {

/// How a widget is matched against the words asked for.
enum class Match
{
    Exact,
    StartsWith,
    Contains,
};

class Journey
{
public:
    /// `window` is the app's window; pictures go to `<dir>/<name>/NN-<step>.png` when `dir` is
    /// not empty.
    Journey(QWidget* window, const QString& dir, const QString& name);

    // What a person sees.
    /// The visible, uncovered widget whose words (button text, label, field text or
    /// placeholder, or accessible name) match; null when none.
    [[nodiscard]] QWidget* find(const QString& words, Match match = Match::Exact) const;
    [[nodiscard]] QList<QWidget*> findAll(const QString& words, Match match = Match::Exact) const;
    /// The same, among the parts of `scope` (a row, a card, a sheet).
    [[nodiscard]] static QWidget* findIn(const QWidget* scope, const QString& words, Match match = Match::Exact);
    /// True when something on screen (a widget, a menu entry) says `words`.
    [[nodiscard]] bool sees(const QString& words, Match match = Match::Contains) const;
    /// Waits, as a person would, up to `ms` for `words` to show; false when they never do.
    [[nodiscard]] bool waitFor(const QString& words, int ms = 5000, Match match = Match::Contains) const;
    [[nodiscard]] bool waitGone(const QString& words, int ms = 5000, Match match = Match::Contains) const;
    /// The open popup menu, if any.
    [[nodiscard]] QMenu* menu() const;
    /// The words of every visible label, button and menu entry, for a failure message.
    [[nodiscard]] QString screenText() const;

    // With the pointer.
    /// Moves the pointer over the widget saying `words` and clicks it; false when there is none
    /// or it is greyed.
    bool click(const QString& words, Match match = Match::Exact);
    bool click(QWidget* widget, const QPoint& at = {}, Qt::MouseButton button = Qt::LeftButton);
    bool rightClick(QWidget* widget);
    bool doubleClick(QWidget* widget);
    bool hover(QWidget* widget);
    /// Rolls the wheel over the page until something saying `words` shows.
    bool scrollTo(const QString& words, Match match = Match::Exact);
    /// Clicks the entry of the open menu that says `words`.
    bool choose(const QString& words, Match match = Match::Exact);
    /// Presses on `from`, drags to `to` in steps and lets go.
    bool drag(QWidget* from, QWidget* to, const QPoint& toAt = {});

    // With the keyboard.
    /// Types `text` into whatever has the keyboard.
    void type(const QString& text);
    void key(int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier);
    void keys(const QKeySequence& sequence);
    /// Presses Tab (or Shift+Tab) until the widget saying `words` has the keyboard, at most
    /// `limit` times; false when it never does. Every stop is written to the focus trail.
    bool tabTo(const QString& words, Match match = Match::Exact, bool backwards = false, int limit = 60);
    /// Tab presses through the open sheet or the window, `count` stops; the trail is returned.
    QStringList tabRound(int count, bool backwards = false);
    /// What has the keyboard, in words.
    [[nodiscard]] QString focusName() const;
    /// Faults of the keyboard's place now: invisible, greyed, covered, or no ring to see.
    [[nodiscard]] QString focusFault() const;
    /// Every focus fault seen so far, one line each.
    [[nodiscard]] QStringList focusFaults() const { return m_focusFaults; }

    // Either way: the pointer, or the keyboard alone when `keysOnly` was set.
    void setKeysOnly(bool keys) { m_keysOnly = keys; }
    [[nodiscard]] bool keysOnly() const { return m_keysOnly; }
    /// Uses the control saying `words`: a click, or Tab to it and Space (Return for a field or a
    /// row).
    bool use(const QString& words, Match match = Match::Exact);
    /// Uses the widget: a click, or Tab to it and Return.
    bool use(QWidget* widget);
    /// Picks the entry of the open menu: a click, or the arrows and Return.
    bool pick(const QString& words, Match match = Match::Exact);
    /// Opens the menu of the widget: a right click, or the keyboard there and the Menu key.
    bool menuOf(QWidget* widget);
    /// Puts the keyboard on the widget with Tab, as a person would; false when Tab never gets there.
    bool tabToWidget(QWidget* widget, bool backwards = false, int limit = 80);

    // Records.
    /// Saves a picture of the window, menus and popups included.
    void shot(const QString& step);
    void note(const QString& line);
    [[nodiscard]] QStringList trail() const { return m_trail; }
    /// The accessibility tree under the window, as a screen reader reads it.
    [[nodiscard]] static QString accessibleTree(QWidget* root);
    /// Writes the notes and the focus trail next to the pictures.
    void writeLog() const;

    /// Words of a widget as a person or a screen reader takes them.
    [[nodiscard]] static QString wordsOf(const QWidget* widget);
    [[nodiscard]] static QString nameOf(const QWidget* widget);
    [[nodiscard]] static bool shown(const QWidget* widget);
    /// The widget and its holders, by class, object name and accessible name: for faults.
    [[nodiscard]] static QString chainOf(const QWidget* widget);
    /// Where the holders of `a` and `b` that share a parent stand in its stack.
    [[nodiscard]] static QString stackingOf(const QWidget* a, const QWidget* b);

private:
    [[nodiscard]] QWindow* keyWindow() const;
    bool tabToWidgetOneWay(const QPointer<QWidget>& widget, bool backwards, int limit);
    void press(int key, Qt::KeyboardModifiers modifiers, const QString& text = {});
    void settle() const;
    void checkFocus();

    QPointer<QWidget> m_window;
    QDir m_dir;
    bool m_saving = false;
    int m_step = 0;
    QStringList m_trail;
    QStringList m_notes;
    QStringList m_focusFaults;
    bool m_keysOnly = false;
    int m_lookedAgain = 0;
};

} // namespace journey
