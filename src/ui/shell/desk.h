#pragma once

#include "ui/shell/shortcuts.h"

#include <QHash>
#include <QObject>
#include <QPointer>

#include <functional>

class QAbstractButton;
class QMenu;
class QShortcut;

namespace tk::ui {
class SettingsSheet;
class ShortcutSheet;
class Sheet;
} // namespace tk::ui

namespace radiobird::ui {

class MainWindow;
class Tray;
class WelcomeSheet;
struct Sources;

namespace model {
class Catalogue;
class Library;
class Options;
class Player;
class Recordings;
} // namespace model

/// The window's place on the desktop: the keys of the shortcut table, the main menu's sheets
/// (Settings, Keyboard shortcuts, What's new, Report a problem, More apps, About), the welcome
/// at the first start, the tray with closing to it, raising the window for a second start, and
/// the notices. Made by the window while it builds itself.
class Desk : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Desk)

public:
    /// The app's hooks for what the desktop does outside the window.
    struct Hooks
    {
        /// Shows a notice on the desktop; without one, the tray's balloon is used. A song's
        /// notice (`song` true) takes the place of the last song's.
        std::function<void(const QString& title, const QString& text, bool song)> notify;
        /// The app's changelog, for What's new; empty when there is none.
        QString changelog;
        /// The version ("0.1.0"), for About and the problem report.
        QString version;
    };

    Desk(MainWindow& window, const Sources& sources);
    ~Desk() override;

    void setHooks(Hooks hooks);

    /// Runs `command` as its key would.
    void run(shortcuts::Command command, int index = 0);
    /// The keys the table set on the window, for tests: one per binding.
    [[nodiscard]] QList<QShortcut*> keys() const { return m_keys; }

    tk::ui::SettingsSheet* openSettings(int page = 0);
    tk::ui::ShortcutSheet* openShortcuts();
    tk::ui::Sheet* openWhatsNew();
    tk::ui::Sheet* openReport();
    tk::ui::Sheet* openMoreApps();
    tk::ui::Sheet* openAbout();
    /// The welcome, once per profile; with `force`, whether it was seen or not.
    WelcomeSheet* openWelcome(bool force = false);
    /// The main menu's entries this class answers for.
    void dressMainMenu(QMenu* menu);

    [[nodiscard]] model::Options* options() const { return m_options; }

    /// The tray and closing to it: on when the desktop has a tray and Settings says so.
    [[nodiscard]] Tray* tray() const { return m_tray; }
    /// Pretends the desktop has a tray or not, for tests.
    void setTrayAvailable(bool available);
    [[nodiscard]] bool trayAvailable() const { return m_trayAvailable; }
    /// The window back from the tray or from behind others: a second start asks for this.
    void raiseWindow();
    /// Quits Radiobird, wherever it was asked from.
    void quit();
    /// The note shown when the window first closes to the tray, while it is open.
    [[nodiscard]] tk::ui::Sheet* closeNote() const { return m_closeNote; }
    /// Starts hidden in the tray, as Start in the tray asks after a start with the computer.
    [[nodiscard]] bool startsInTray() const;

Q_SIGNALS:
    /// The window was closed to the tray (it hides) or not (Radiobird quits).
    void closedToTray();
    void quitRequested();
    /// A notice was shown, for tests: its title and words.
    void noticeShown(const QString& title, const QString& text);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void installKeys();
    /// Closing the window: to the tray, with the note the first time, or quitting.
    bool closeToTray();
    void hideToTray();
    void notify(const QString& title, const QString& text, bool song);
    void watchNotices();

    MainWindow& m_window;
    model::Catalogue& m_catalogue;
    model::Library& m_library;
    model::Player& m_player;
    model::Recordings* m_recordings;
    model::Options* m_options;
    Hooks m_hooks;
    QList<QShortcut*> m_keys;
    /// Buttons whose key the table took over, by the key: the key clicks them while they show.
    QHash<QString, QPointer<QAbstractButton>> m_owners;
    Tray* m_tray = nullptr;
    bool m_trayAvailable = false;
    bool m_quitting = false;
    bool m_noteShownThisRun = false;
    QPointer<tk::ui::Sheet> m_closeNote;
    QString m_lastSong;
    int m_recordingCount = 0;
};

} // namespace radiobird::ui
