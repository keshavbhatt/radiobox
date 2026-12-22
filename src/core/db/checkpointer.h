#pragma once

#include <QObject>
#include <QString>
#include <QThreadPool>
#include <QTimer>

#include <chrono>

namespace radiobox::core::db {

class Connection;

/// Takes the WAL checkpoints of a connection used on the window's thread off that thread.
///
/// SQLite checkpoints in the commit that fills its log, and a checkpoint syncs the file to
/// disk: on the window's thread that stalls the window (182 ms in one favourite's pin on CI).
/// After start() the connection no longer checkpoints by itself; on a timer, a connection of
/// the checkpointer's own does it on a thread of its own, in the mode that never blocks writers.
class Checkpointer : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(Checkpointer)

public:
    explicit Checkpointer(QObject* parent = nullptr);
    ~Checkpointer() override;

    /// A file database only; ":memory:" has no log to move.
    bool start(const Connection& connection, std::chrono::milliseconds every = std::chrono::seconds(30));
    /// Waits for a checkpoint under way; the connection is left as it is.
    void stop();
    /// Starts a checkpoint at once, unless one is under way.
    void checkpointNow();

private:
    QTimer m_timer;
    QThreadPool m_pool;
    QString m_path;
};

} // namespace radiobox::core::db
