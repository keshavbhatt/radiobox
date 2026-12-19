#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace radiobird::ui {
class MainWindow;
namespace model {
class Player;
}
} // namespace radiobird::ui

namespace radiobird::app {

/// What a start asks of Radiobird beyond opening it (D7): `radiobird <address, file or name>`,
/// `radiobird --play-stop`, `radiobird --next`. A second start hands it to the Radiobird that runs;
/// a first start does it once the window is up.
struct Command
{
    enum class Kind
    {
        /// Bring the window forward.
        Activate,
        /// A station's address (http or https, a playlist link), a playlist file, or words to
        /// look for in the station list.
        Open,
        /// Stop what plays, or play the last station again.
        PlayStop,
        /// The next favourite.
        Next,
    };
    Kind kind = Kind::Activate;
    QString what;

    /// From the command line's options and its first free argument; a file named there is made
    /// absolute against `workingDirectory`, since the Radiobird that runs may be elsewhere.
    [[nodiscard]] static Command parse(bool playStop, bool next, const QStringList& positional,
                                       const QString& workingDirectory);
    [[nodiscard]] static Command fromJson(const QJsonObject& json);
    [[nodiscard]] QJsonObject toJson() const;
    /// It only brings the window forward.
    [[nodiscard]] bool isActivate() const { return kind == Kind::Activate; }
};

/// Does `command` in `window`: plays or stops, plays the next favourite (both without bringing the
/// window forward), or brings the window forward and opens an address in Add a station, a playlist
/// file in Import, or words in the search.
void runCommand(const Command& command, ui::MainWindow& window, ui::model::Player& player);

} // namespace radiobird::app
