#pragma once

class QCoreApplication;

namespace radiobird::app {

/// A logout, a shutdown or Ctrl+C in a terminal (SIGTERM, SIGHUP, SIGINT) quits the way the
/// Quit menu item does: a recording is finished and named, the databases are closed.
void quitOnSignals(QCoreApplication& app);

} // namespace radiobird::app
