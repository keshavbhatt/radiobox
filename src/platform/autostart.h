#pragma once

#include <QObject>
#include <QString>

#include <functional>

namespace radiobird::platform {

/// "Start with the computer": Radiobird starts when the user logs in, with `--autostart`.
/// A run with `--profile <name>` has an entry of its own that starts that profile, so the usual
/// entry is never touched by it.
///
/// On Linux a desktop entry in the user's autostart folder (inside a snap that folder is the
/// snap's own, which snapd reads through the app's `autostart:` key). In a Flatpak the
/// Background portal is asked instead, as the sandbox cannot write the host's folder.
class Autostart
{
public:
    /// The command line argument an automatic start carries.
    static constexpr QStringView kArgument = u"--autostart";

    /// Turns it on or off; false when it could not be written. In a Flatpak the portal may ask
    /// the user first: `refused` runs later, while `context` lives, if turning it on was refused.
    static bool set(bool on, QObject* context = nullptr, std::function<void()> refused = {});
    [[nodiscard]] static bool isSet();
    /// The desktop entry written, for the tests.
    [[nodiscard]] static QString entryPath();
};

} // namespace radiobird::platform
