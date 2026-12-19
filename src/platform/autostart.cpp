#include "platform/autostart.h"

#include "platform/platform_logging.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>

#ifdef RADIOBIRD_HAVE_DBUS
#include <QDBusConnection>
#include <QDBusMessage>
#include <QVariantMap>
#endif

using namespace Qt::StringLiterals;

namespace radiobird::platform {

namespace {

constexpr QStringView kEntryName = u"com.ktechpit.radiobird.desktop";

#ifdef RADIOBIRD_HAVE_DBUS
bool askPortal(bool on)
{
    QDBusMessage ask = QDBusMessage::createMethodCall(u"org.freedesktop.portal.Desktop"_s,
                                                      u"/org/freedesktop/portal/desktop"_s,
                                                      u"org.freedesktop.portal.Background"_s, u"RequestBackground"_s);
    QVariantMap options;
    options.insert(u"reason"_s, QCoreApplication::translate("radiobird::platform", "To start with the computer"));
    options.insert(u"autostart"_s, on);
    options.insert(u"commandline"_s, QStringList{u"radiobird"_s, Autostart::kArgument.toString()});
    options.insert(u"dbus-activatable"_s, false);
    ask << QString() << options;
    return QDBusConnection::sessionBus().send(ask);
}
#endif

} // namespace

QString Autostart::entryPath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation))
        .filePath(u"autostart/"_s + kEntryName);
}

bool Autostart::isSet()
{
    return QFile::exists(entryPath());
}

bool Autostart::set(bool on)
{
#ifdef RADIOBIRD_HAVE_DBUS
    if (qEnvironmentVariableIsSet("FLATPAK_ID")) {
        return askPortal(on);
    }
#endif
    const QString path = entryPath();
    if (!on) {
        return !QFile::exists(path) || QFile::remove(path);
    }
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        qCWarning(lcPlatform) << "cannot write" << path;
        return false;
    }
    // In a snap the command is the snap's own; elsewhere the program that runs now.
    const QString program = qEnvironmentVariableIsSet("SNAP") ? u"radiobird"_s
                                                              : QCoreApplication::applicationFilePath();
    const QString entry = u"[Desktop Entry]\n"
                          u"Type=Application\n"
                          u"Name=Radiobird\n"
                          u"Icon=com.ktechpit.radiobird\n"
                          u"Exec=\"%1\" %2\n"
                          u"X-GNOME-Autostart-enabled=true\n"
                          u"NoDisplay=true\n"_s.arg(program, kArgument);
    file.write(entry.toUtf8());
    return file.commit();
}

} // namespace radiobird::platform
