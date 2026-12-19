#include "app/quit_signals.h"

#include <QCoreApplication>

#ifdef Q_OS_UNIX
#include <QSocketNotifier>

#include <csignal>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace radiobird::app {

#ifdef Q_OS_UNIX
namespace {

int g_wake[2] = {-1, -1};

void onSignal(int /*signal*/)
{
    const char byte = 1;
    // Only what is safe in a signal handler: one write to a socket the event loop watches.
    [[maybe_unused]] const ssize_t written = ::write(g_wake[1], &byte, 1);
}

} // namespace

void quitOnSignals(QCoreApplication& app)
{
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, g_wake) != 0) {
        return;
    }
    auto* notifier = new QSocketNotifier(g_wake[0], QSocketNotifier::Read, &app);
    QObject::connect(notifier, &QSocketNotifier::activated, &app, [notifier] {
        char byte = 0;
        [[maybe_unused]] const ssize_t read = ::read(g_wake[0], &byte, 1);
        notifier->setEnabled(false);
        // exit(), not quit(): quit() first asks each window to close, and a window that closes
        // to the tray says no, so the app would stay.
        QCoreApplication::exit(0);
    });
    struct sigaction action = {};
    action.sa_handler = onSignal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESTART;
    for (const int signal : {SIGTERM, SIGHUP, SIGINT}) {
        sigaction(signal, &action, nullptr);
    }
}
#else
void quitOnSignals(QCoreApplication& /*app*/) {}
#endif

} // namespace radiobird::app
