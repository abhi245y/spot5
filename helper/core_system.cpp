// spot5 - The few platform services the shared code needs, for the core payload.
// SPDX-License-Identifier: GPL-3.0-or-later

#include "platform/ps5/system.hpp"

#include <sys/stat.h>
#include <unistd.h>

#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <mutex>

#include <ps5/klog.h>

namespace
{
constexpr const char *kLog = "/data/spot5/logs/core.log";
constexpr const char *kPrevious = "/data/spot5/logs/core.prev.log";
constexpr long kMaxLog = 2 * 1024 * 1024;

// stdout is the log file, so cspot's own lines land there too.
void open_log()
{
    mkdir("/data/spot5", 0755);
    mkdir("/data/spot5/logs", 0755);
    std::rename(kLog, kPrevious);
    if (std::freopen(kLog, "w", stdout))
        std::setvbuf(stdout, nullptr, _IOLBF, 4096);
}
} // namespace

namespace hui::sys
{

std::int64_t monotonic_us()
{
    timespec time{};
    clock_gettime(CLOCK_MONOTONIC, &time);
    return static_cast<std::int64_t>(time.tv_sec) * 1000000 + time.tv_nsec / 1000;
}

void log(const char *format, ...)
{
    static std::mutex lock;
    std::scoped_lock guard(lock);
    static bool open = false;
    if (!open || std::ftell(stdout) > kMaxLog)
        open_log();
    open = true;
    char line[512];
    va_list arguments;
    va_start(arguments, format);
    std::vsnprintf(line, sizeof line, format, arguments);
    va_end(arguments);
    std::printf("%10.3f %s\n", static_cast<double>(monotonic_us()) / 1e6, line);
    klog_printf("[SPOT5-CORE] %s\n", line);
}

void sleep_us(std::uint32_t microseconds)
{
    usleep(microseconds);
}

} // namespace hui::sys
