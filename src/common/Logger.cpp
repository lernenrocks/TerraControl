#include "common/Logger.h"

#include <ctime>

namespace
{
    constexpr time_t TIME_PLAUSIBLE_FROM = 1767225600; // 2026-01-01 UTC, below: clock not set yet

    // Local time from the system clock (Clock sets it from RTC/NTP), seconds since boot without it
    void timestamp(char *buffer, size_t len)
    {
        const time_t now = time(nullptr);
        if (now < TIME_PLAUSIBLE_FROM)
        {
            snprintf(buffer, len, "boot+%lus", millis() / 1000);
            return;
        }
        tm t = {};
        localtime_r(&now, &t);
        strftime(buffer, len, "%Y-%m-%d %H:%M:%S", &t);
    }
}

namespace Logger
{
    void log(ErrorLevel err, const char *msg)
    {
        char errPrefix[16] = {};
        switch (err)
        {
        case ErrorLevel::MESSAGE:
            strncpy(errPrefix, "[MESSAGE]", sizeof(errPrefix));
            break;
        case ErrorLevel::WARN:
            strncpy(errPrefix, "[WARN]", sizeof(errPrefix));
            break;
        case ErrorLevel::ERROR:
            strncpy(errPrefix, "[ERROR]", sizeof(errPrefix));
            break;
        }
        char stamp[32] = {};
        timestamp(stamp, sizeof(stamp));
        Serial.printf("%s %s %s\n", stamp, errPrefix, msg);
    }
}