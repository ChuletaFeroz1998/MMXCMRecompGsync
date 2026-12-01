#pragma once
#include <chrono>
#include <cstdint>
#include <ctime>

// The IPL clock stores the local calendar time as seconds since 2000. It
// has no timezone field. Use a monotonic counter after seeding the CPU.
inline uint32_t gc_clock_seconds() {
    auto now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    using namespace std::chrono;
    sys_days today = year{local.tm_year + 1900} / (local.tm_mon + 1) / local.tm_mday;
    auto date = today - sys_days{year{2000} / 1 / 1};
    return static_cast<uint32_t>((duration_cast<seconds>(date) + hours(local.tm_hour) +
                                  minutes(local.tm_min) + seconds(local.tm_sec)).count());
}
