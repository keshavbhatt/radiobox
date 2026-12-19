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

constexpr QStringView kEntryId = u"com.ktechpit.radiobird";

/// The profile this run keeps its data under: "radiobird-<profile>" names the application.
QString profile()
{
    const QString name = QCoreApplication::applicationName();
    const qsizetype dash = name.indexOf(u'-');
    return dash < 0 ? QString() : name.mid(dash + 1);
}

/// What follows the program on the command line.
QStringList arguments()
{
    QStringList list{Autostart::kArgument.toString()};
    if (const QString name = profile(); !name.isEmpty()) {
        list << u"--profile"_s << name;
    }
    return list;
}

#ifdef RADIOBIRD_HAVE_DBUS
bool askPortal(bool on)
{
    QDBusMessage ask = QDBusMessage::createMethodCall(u"org.freedesktop.portal.Desktop"_s,
                                                      u"/org/freedesktop/portal/desktop"_s,
                                                      u"org.freedesktop.portal.Background"_s, u"RequestBackground"_s);
    QVariantMap options;
    options.insert(u"reason"_s, QCoreApplication::translate("radiobird::platform", "To start with the computer"));
    options.insert(u"autostart"_s, on);
    options.insert(u"commandline"_s, QStringList{u"radiobird"_s} + arguments());
    options.insert(u"dbus-activatable"_s, false);
    ask << QString() << options;
    return QDBusConnection::sessionBus().send(ask);
}
#endif

} // namespace

QString Autostart::entryPath()
{
    // A profile has an entry of its own, so trying one never changes how the usual one starts.
    const QString name = profile();
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation))
        .filePath(u"autostart/"_s + kEntryId + (name.isEmpty() ? QString() : u'-' + name) + u".desktop"_s);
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
                          u"NoDisplay=true\n"_s.arg(program, arguments().join(u' '));
    file.write(entry.toUtf8());
    return file.commit();
}

} // namespace radiobird::platform
