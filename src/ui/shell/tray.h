#pragma once

#include <QObject>
#include <QPointer>

class QMenu;
class QSystemTrayIcon;

namespace radiobird::ui {

namespace model {
class Library;
class Player;
class PlayerTools;
} // namespace model

/// The radio by the clock: a click brings the window back, and its menu plays, stops, records,
/// changes station among the first nine favourites, sets the sleep timer, and quits.
class Tray : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Tray)

public:
    Tray(model::Player& player, model::Library& library, model::PlayerTools* tools, QObject* parent = nullptr);
    ~Tray() override;

    /// The desktop shows a tray.
    [[nodiscard]] static bool desktopHasTray();
    void setShown(bool shown);
    [[nodiscard]] bool isShown() const;
    [[nodiscard]] QSystemTrayIcon* icon() const { return m_icon; }
    /// The menu, filled for what plays now.
    QMenu* menu();
    /// Fills the menu for what plays now (it is filled again each time it opens).
    void fill();
    /// A balloon by the tray, for a notice when the desktop has no other way.
    void showMessage(const QString& title, const QString& text);

Q_SIGNALS:
    void openRequested();
    void quitRequested();
    /// Another time, from the sleep timer's menu: it is asked in the window.
    void sleepTimeRequested();
    /// The radio was clicked: the window comes back, or hides when it is in front.
    void activated();

private:
    void showState();

    model::Player& m_player;
    model::Library& m_library;
    model::PlayerTools* m_tools;
    QSystemTrayIcon* m_icon;
    QPointer<QMenu> m_menu;
    QPointer<QMenu> m_sleep;
};

} // namespace radiobird::ui
