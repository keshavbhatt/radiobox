#pragma once

#include "core/single_instance.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QJsonObject>

#include <chrono>
#include <future>

/// Sends `command` as a second start would, from another thread, while this thread keeps its
/// events going: the first start lives in this same process here, and on Windows a pipe takes
/// a line only once the other end reads it, which it cannot do while this thread waits.
inline bool sendFromASecondStart(const radiobox::core::SingleInstance& second, const QJsonObject& command)
{
    auto sent = std::async(std::launch::async, [&second, command] { return second.sendToPrimary(command); });
    const QDeadlineTimer deadline(10'000);
    while (sent.wait_for(std::chrono::milliseconds(10)) != std::future_status::ready && !deadline.hasExpired()) {
        QCoreApplication::processEvents();
    }
    return sent.get();
}
