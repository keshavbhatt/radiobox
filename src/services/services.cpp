#include "services/services.h"

#include "core/app_paths.h"
#include "services/logging.h"

namespace radiobird::services {

Services::Services(QObject* parent)
    : QObject(parent)
{}

Services::~Services()
{
    stop();
}

bool Services::start()
{
    if (m_running) {
        return true;
    }
    const bool folders = core::paths::ensure();
    m_running = true;
    qCDebug(lcServices) << "started";
    return folders;
}

void Services::stop()
{
    if (!m_running) {
        return;
    }
    m_running = false;
    qCDebug(lcServices) << "stopped";
}

} // namespace radiobird::services
