#pragma once

#include <QObject>

namespace radiobird::services {

/// Starts and stops the app's services in order: the folders they keep their files in now; the
/// catalogue and the player as they are built.
class Services : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Services)

public:
    explicit Services(QObject* parent = nullptr);
    ~Services() override;

    /// False when a service could not start; the app can still run without it.
    bool start();
    void stop();
    [[nodiscard]] bool isRunning() const { return m_running; }

private:
    bool m_running = false;
};

} // namespace radiobird::services
