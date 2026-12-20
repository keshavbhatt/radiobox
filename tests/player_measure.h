#pragma once

#include <QElapsedTimer>
#include <QTest>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#undef small // rpcndr.h's name for char; the tests use the word
#else
#include <sys/resource.h>
#endif

/// The share of one CPU core this process used while `wait` ran, in per cent.
template<typename Wait>
double cpuPercentWhile(Wait wait)
{
    const auto cpuMs = [] {
#ifdef Q_OS_WIN
        FILETIME created{};
        FILETIME ended{};
        FILETIME kernel{};
        FILETIME user{};
        GetProcessTimes(GetCurrentProcess(), &created, &ended, &kernel, &user);
        const auto ticks = [](const FILETIME& t) {
            return (static_cast<quint64>(t.dwHighDateTime) << 32) | t.dwLowDateTime;
        };
        return double(ticks(kernel) + ticks(user)) / 10'000.0; // 100 ns ticks
#else
        rusage usage{};
        getrusage(RUSAGE_SELF, &usage);
        return (double(usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) * 1000.0) +
               (double(usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) / 1000.0);
#endif
    };
    QElapsedTimer wall;
    const double before = cpuMs();
    wall.start();
    wait();
    const double used = cpuMs() - before;
    return 100.0 * used / double(std::max<qint64>(wall.elapsed(), 1));
}
