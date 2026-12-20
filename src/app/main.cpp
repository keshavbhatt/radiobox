#include "app/command_line.h"
#include "app/quit_signals.h"
#include "app/start_watch.h"
#include "app/version.h"
#include "app/window_start.h"
#include "core/profile.h"
#include "core/settings/settings.h"
#include "core/single_instance.h"
#include "services/player/mpv_library.h"
#include "services/services.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDir>
#include <QIcon>
#include <QJsonObject>
#include <QLocale>
#include <QLoggingCategory>

#include <cstdio>

using namespace Qt::StringLiterals;
using namespace radiobox;
using radiobox::app::quitOnSignals;

namespace {

Q_LOGGING_CATEGORY(lcApp, "radiobox.app", QtInfoMsg)

QString words(const char* text)
{
    return QCoreApplication::translate("main", text);
}

void printLine(std::FILE* stream, const QString& text)
{
    std::fputs((text + u'\n').toLocal8Bit().constData(), stream);
}

} // namespace

int main(int argc, char* argv[])
{
    app::markStart("main");
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QString::fromLatin1(app::version::kOrganizationName));
    QCoreApplication::setOrganizationDomain(QString::fromLatin1(app::version::kOrganizationDomain));
    QCoreApplication::setApplicationName(QString::fromLatin1(app::version::kApplicationName));
    QCoreApplication::setApplicationVersion(QString::fromLatin1(app::version::kVersion));
    // The window's app id on Wayland and its desktop file on X11: the taskbar groups the window
    // with the launcher, and the desktop finds the icon and the name, whatever the profile.
    QGuiApplication::setDesktopFileName(QString::fromLatin1(app::version::kDesktopId));
    const QString displayName = QString::fromLatin1(app::version::kDisplayName);
    // The name the desktop shows for the tray icon (its title in the panel's settings) and the
    // one window titles end with, "Small player - Radiobox", whatever the profile is called.
    // Every window's title ends with it, so Qt adds nothing of its own to a title.
    QGuiApplication::setApplicationDisplayName(displayName);
    // The icon of every window: the installed one when the icon theme has it, else the copy inside
    // the program. Desktops that take a window's own icon (Wayland's toplevel icon, X11) show it
    // even before the desktop file is installed.
    const QString desktopId = QString::fromLatin1(app::version::kDesktopId);
    QGuiApplication::setWindowIcon(QIcon::fromTheme(desktopId, QIcon(u":/radiobox/"_s + desktopId + u".svg"_s)));
    // The words are English; dates and numbers are written as the English of the user's region
    // writes them ("16 December 2026", "9.420" in Germany), never in a language the window is not in.
    QLocale::setDefault(QLocale(QLocale::English, QLocale::system().territory()));

    QCommandLineParser parser;
    parser.setApplicationDescription(words(QT_TRANSLATE_NOOP("main", "Play stations worldwide.")));
    parser.addHelpOption();
    const QCommandLineOption versionOption({u"v"_s, u"version"_s},
                                           words(QT_TRANSLATE_NOOP("main", "Show the version and exit.")));
    const QCommandLineOption profileOption(
        u"profile"_s,
        //: <name> is the value given after --profile; keep it as written.
        words(QT_TRANSLATE_NOOP("main", "Keep settings and data apart from the usual ones, under <name>.")),
        //: The value's name in the help: --profile <name>.
        words(QT_TRANSLATE_NOOP("main", "name")));
    const QCommandLineOption demoOption(
        u"demo"_s, words(QT_TRANSLATE_NOOP("main", "Show invented stations instead of the real list, for pictures.")));
    const QCommandLineOption autostartOption(
        u"autostart"_s,
        words(QT_TRANSLATE_NOOP("main", "Started with the computer: stay in the tray if Settings say so.")));
    const QCommandLineOption playStopOption(
        u"play-stop"_s, words(QT_TRANSLATE_NOOP("main", "Stop what plays, or play the last station again.")));
    const QCommandLineOption nextOption(u"next"_s, words(QT_TRANSLATE_NOOP("main", "Play the next favourite.")));
    parser.addPositionalArgument(
        //: The free argument's name in the help; keep it one word.
        words(QT_TRANSLATE_NOOP("main", "station")),
        words(QT_TRANSLATE_NOOP("main", "A station's address to add, a playlist file to import, or words to look for.")),
        //: How the free argument is shown in the help's first line.
        words(QT_TRANSLATE_NOOP("main", "[station]")));
    // For the packages' CI: loads libmpv as a run would and starts a player that sends no sound.
    QCommandLineOption checkPlayerOption(u"check-player"_s, u"Load the player library and exit."_s);
    checkPlayerOption.setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOptions(
        {versionOption, profileOption, demoOption, autostartOption, playStopOption, nextOption, checkPlayerOption});
    parser.process(app);

    if (parser.isSet(versionOption)) {
        printLine(stdout, displayName + u' ' + QCoreApplication::applicationVersion() + u" ("_s +
                              QString::fromLatin1(app::version::kGitRevision) + u')');
        return 0;
    }
    if (parser.isSet(checkPlayerOption)) {
        const services::MpvLibrary* mpv = services::MpvLibrary::instance();
        if (mpv == nullptr) {
            printLine(stderr, u"no player: "_s + services::MpvLibrary::lastError());
            return 1;
        }
        const QString version = mpv->version();
        printLine(stdout, u"libmpv "_s + version + u" from "_s + mpv->fileName() +
                              (mpv->api().hasRender() ? u", with the render API"_s : u", without the render API"_s));
        return !version.isEmpty() && mpv->api().hasRender() ? 0 : 1;
    }

    const QString profile = parser.value(profileOption);
    if (parser.isSet(profileOption) && !core::isValidProfileName(profile)) {
        printLine(stderr, words(QT_TRANSLATE_NOOP("main", "A profile name is 1 to 64 letters, digits, - or _.")));
        return 2;
    }
    QCoreApplication::setApplicationName(
        core::applicationNameFor(QString::fromLatin1(app::version::kApplicationName), profile));

    const app::Command command = app::Command::parse(parser.isSet(playStopOption), parser.isSet(nextOption),
                                                     parser.positionalArguments(), QDir::currentPath());
    const core::SingleInstance instance(core::instanceKeyFor(QCoreApplication::applicationName()));
    if (instance.isSecondary()) {
        // A start with the computer finds Radiobox already open: nothing to bring forward.
        if (parser.isSet(autostartOption)) {
            return 0;
        }
        return instance.sendToPrimary(command.toJson()) ? 0 : 1;
    }

    quitOnSignals(app);
    const core::Settings settings;
    services::Services services;
    services.start();
    qCDebug(lcApp) << "settings in" << settings.fileName();
    const bool demo = parser.isSet(demoOption) || qEnvironmentVariableIntValue("RADIOBOX_DEMO") == 1;
    const int code = app::runWindow(app, demo, &instance, parser.isSet(autostartOption), command);
    services.stop();
    return code;
}
