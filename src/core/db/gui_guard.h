#pragma once

#include <QElapsedTimer>

namespace radiobox::core::db {

/// The longest a database call may hold the window's thread, in ms; RADIOBOX_DB_BUDGET_MS
/// gives another (the Windows CI, where every file write is scanned).
inline constexpr int kGuiBudgetMs = 5;

/// Times a database call. One that runs on the window's thread for longer than kGuiBudgetMs is
/// logged as a warning in the category radiobox.db.gui ("... on the window's thread ..."), so a
/// read that makes the window wait shows in the log and fails the tests that look for it.
/// Armed in debug builds, with RADIOBOX_DB_GUARD=1 in the environment, or by setGuardArmed().
class GuiGuard
{
public:
    explicit GuiGuard(const char* what);
    ~GuiGuard();
    Q_DISABLE_COPY_MOVE(GuiGuard)

    /// The database work of every call timed on this thread is done: what follows (a change
    /// signal and the views it updates) is not counted.
    static void finishAll();

private:
    void finish();

    const char* m_what;
    QElapsedTimer m_clock;
};

void setGuardArmed(bool armed);
[[nodiscard]] bool guardArmed();

} // namespace radiobox::core::db

// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): the call's own name, as only a macro can give it
#define RADIOBOX_DB_GUARD() const radiobox::core::db::GuiGuard radioboxDbGuard(static_cast<const char*>(__func__))
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define RADIOBOX_DB_DONE() radiobox::core::db::GuiGuard::finishAll()
