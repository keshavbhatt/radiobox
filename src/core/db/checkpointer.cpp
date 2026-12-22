#include "core/db/checkpointer.h"

#include "core/db/connection.h"
#include "core/db/logging.h"

using namespace Qt::StringLiterals;

namespace radiobox::core::db {

Checkpointer::Checkpointer(QObject* parent)
    : QObject(parent)
{
    m_pool.setMaxThreadCount(1);
    m_timer.setTimerType(Qt::VeryCoarseTimer);
    connect(&m_timer, &QTimer::timeout, this, &Checkpointer::checkpointNow);
}

Checkpointer::~Checkpointer()
{
    stop();
}

bool Checkpointer::start(const Connection& connection, std::chrono::milliseconds every)
{
    stop();
    if (connection.path().isEmpty() || connection.path() == u":memory:"_s ||
        !connection.exec(u"PRAGMA wal_autocheckpoint = 0"_s)) {
        return false;
    }
    m_path = connection.path();
    m_timer.start(every);
    return true;
}

void Checkpointer::stop()
{
    m_timer.stop();
    m_pool.waitForDone();
    m_path.clear();
}

void Checkpointer::checkpointNow()
{
    if (m_path.isEmpty() || m_pool.activeThreadCount() > 0) {
        return;
    }
    m_pool.start([path = m_path] {
        Connection own;
        if (!own.open(path) || !own.exec(u"PRAGMA wal_checkpoint(PASSIVE)"_s)) {
            qCDebug(lcDb) << "no checkpoint of" << path;
        }
    });
}

} // namespace radiobox::core::db
