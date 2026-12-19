#include "app/quit_signals.h"
#include "app/start_watch.h"
#include "app/version.h"
#include "app/window_start.h"
#include "core/profile.h"
#include "core/settings/settings.h"
#include "core/single_instance.h"
#include "services/services.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QJsonObject>
#include <QLoggingCategory>

#include <cstdio>

using namespace Qt::StringLiterals;
using namespace radiobird;
using radiobird::app::quitOnSignals;

namespace {

Q_LOGGING_CATEGORY(lcApp, "radiobird.app", QtInfoMsg)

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
    const QString displayName = QString::fromLatin1(app::version::kDisplayName);

    QCommandLineParser parser;
    parser.setApplicationDescription(u"Play stations worldwide."_s);
    parser.addHelpOption();
    const QCommandLineOption versionOption({u"v"_s, u"version"_s}, u"Show the version and exit."_s);
    const QCommandLineOption profileOption(
        u"profile"_s, u"Keep settings and data apart from the usual ones, under <name>."_s, u"name"_s);
    const QCommandLineOption demoOption(u"demo"_s, u"Show invented stations instead of the real list, for pictures."_s);
    const QCommandLineOption autostartOption(u"autostart"_s,
                                             u"Started with the computer: stay in the tray if Settings say so."_s);
    parser.addOptions({versionOption, profileOption, demoOption, autostartOption});
    parser.process(app);

    if (parser.isSet(versionOption)) {
        printLine(stdout, displayName + u' ' + QCoreApplication::applicationVersion() + u" ("_s +
                              QString::fromLatin1(app::version::kGitRevision) + u')');
        return 0;
    }

    const QString profile = parser.value(profileOption);
    if (parser.isSet(profileOption) && !core::isValidProfileName(profile)) {
        printLine(stderr, u"A profile name is 1 to 64 letters, digits, - or _."_s);
        return 2;
    }
    QCoreApplication::setApplicationName(
        core::applicationNameFor(QString::fromLatin1(app::version::kApplicationName), profile));

    const core::SingleInstance instance(core::instanceKeyFor(QCoreApplication::applicationName()));
    if (instance.isSecondary()) {
        // A start with the computer finds Radiobird already open: nothing to bring forward.
        if (parser.isSet(autostartOption)) {
            return 0;
        }
        return instance.sendToPrimary(QJsonObject{{u"command"_s, u"activate"_s}}) ? 0 : 1;
    }

    quitOnSignals(app);
    const core::Settings settings;
    services::Services services;
    services.start();
    qCDebug(lcApp) << "settings in" << settings.fileName();
    const bool demo = parser.isSet(demoOption) || qEnvironmentVariableIntValue("RADIOBIRD_DEMO") == 1;
    const int code = app::runWindow(app, demo, &instance, parser.isSet(autostartOption));
    services.stop();
    return code;
}
