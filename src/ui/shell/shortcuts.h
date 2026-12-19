#pragma once

#include "tk/ui/shared.h"

#include <QKeySequence>
#include <QList>
#include <QString>

/// The window's keys, in one table: it sets them, and the Keyboard shortcuts sheet and the
/// Shortcuts page of Settings are drawn from it, so the list cannot say what the keys do not do.
namespace radiobird::ui::shortcuts {

/// What a key does.
enum class Command
{
    PlayOrStop,
    NextFavourite,
    PreviousFavourite,
    /// `index` 0 to 8: the favourite at that place.
    Preset,
    Louder,
    Quieter,
    Mute,
    Record,
    Equalizer,
    NowPlaying,
    FullVisualizer,
    SmallPlayer,
    Search,
    AddToFavourites,
    AddStation,
    Edit,
    SearchHistory,
    Back,
    MainMenu,
    Settings,
    Shortcuts,
    Quit,
};

/// One key and what it does.
struct Binding
{
    QKeySequence key;
    Command command;
    int index = 0;
};

/// A line of the list: its words, the keys as the list writes them, and the keys themselves.
struct Line
{
    QString id;
    QString text;
    /// In portable text, as the shortcut sheet takes them: ';' between the keys of two actions
    /// named in one line, or a range written out ("Ctrl+1 to Ctrl+9").
    QString keys;
    QList<Binding> bindings;
};

struct Group
{
    QString id;
    QString name;
    QList<Line> lines;
};

/// Playing, Stations, General.
[[nodiscard]] const QList<Group>& table();
/// Every binding of the table.
[[nodiscard]] QList<Binding> bindings();
/// The table as the shortcut sheet takes it.
[[nodiscard]] QList<tk::ui::ShortcutGroup> sheetGroups();
/// The keys of a line as the desktop writes them, for key caps: "Ctrl+Right, Ctrl+Left".
[[nodiscard]] QStringList capsOf(const Line& line);
/// The keys of `command` in the table (the first index only for presets).
[[nodiscard]] QList<QKeySequence> keysOf(Command command);
/// The sheet draws each key it is given; a range ("Ctrl+1 to Ctrl+9") is put in its cap here,
/// now and after each search.
void showRanges(tk::ui::ShortcutSheet* sheet);

} // namespace radiobird::ui::shortcuts
