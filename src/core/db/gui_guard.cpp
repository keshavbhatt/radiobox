#include "core/db/gui_guard.h"

#include <QLoggingCategory>
#include <QList>
#include <QThread>

#include <atomic>

namespace radiobox::core::db {

namespace {

Q_LOGGING_CATEGORY(lcGui, "radiobox.db.gui", QtWarningMsg)

bool armedAtStart()
{
#ifdef NDEBUG
    return qEnvironmentVariableIntValue("RADIOBOX_DB_GUARD") == 1;
#else
    return !qEnvironmentVariableIsSet("RADIOBOX_DB_GUARD") || qEnvironmentVariableIntValue("RADIOBOX_DB_GUARD") == 1;
#endif
}

/// The calls being timed on this thread, innermost last.
thread_local QList<GuiGuard*> active;

std::atomic<bool>& armed()
{
    static std::atomic<bool> on{armedAtStart()};
    return on;
}

} // namespace

void setGuardArmed(bool on)
{
    armed().store(on);
}

bool guardArmed()
{
    return armed().load();
}

GuiGuard::GuiGuard(const char* what)
    : m_what(what)
{
    if (armed().load(std::memory_order_relaxed) && QThread::isMainThread()) {
        m_clock.start();
        active.append(this);
    }
}

GuiGuard::~GuiGuard()
{
    finish();
}

void GuiGuard::finish()
{
    if (!m_clock.isValid()) {
        return;
    }
    active.removeOne(this);
    static const int budget = [] {
        bool ok = false;
        const int given = qEnvironmentVariableIntValue("RADIOBOX_DB_BUDGET_MS", &ok);
        return ok && given > 0 ? given : kGuiBudgetMs;
    }();
    if (const qint64 ms = m_clock.elapsed(); ms > budget) {
        qCWarning(lcGui, "database call on the window's thread took %lld ms: %s", ms, m_what);
    }
    m_clock.invalidate();
}

void GuiGuard::finishAll()
{
    const QList<GuiGuard*> now = active;
    for (GuiGuard* guard : now) {
        guard->finish();
    }
}

} // namespace radiobox::core::db
