#pragma once

#include <QElapsedTimer>
#include <QTest>

#include <sys/resource.h>

/// The share of one CPU core this process used while `wait` ran, in per cent. Linux only, like
/// the measurements it serves.
template<typename Wait>
double cpuPercentWhile(Wait wait)
{
    const auto cpuMs = [] {
        rusage usage{};
        getrusage(RUSAGE_SELF, &usage);
        return (double(usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) * 1000.0) +
               (double(usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) / 1000.0);
    };
    QElapsedTimer wall;
    const double before = cpuMs();
    wall.start();
    wait();
    const double used = cpuMs() - before;
    return 100.0 * used / double(std::max<qint64>(wall.elapsed(), 1));
}
