#include "system/Clock.h"
#include "common/Logger.h"
#include <Wire.h>
#include <RTClib.h>
#include <sys/time.h>
#include <atomic>
#include <esp_sntp.h>

namespace
{
    RTC_DS3231 rtc;
    std::atomic<bool> valid{false};
    constexpr const uint32_t MIN_VALID_YEAR = 2026;
    constexpr const char CET_TZ[] = "CET-1CEST,M3.5.0,M10.5.0/3";
    constexpr const long NTP_INTERVAL_MS = 86400000;
    constexpr const char NTP_SERVER[] = "de.pool.ntp.org";
}

namespace Clock
{
    bool init()
    {
        setenv("TZ", CET_TZ, 1);
        tzset();
        Wire.begin(I2C_SDA, I2C_SCL);
        if (!rtc.begin(&Wire))
        {
            Logger::log(Logger::ErrorLevel::WARN, "RTC not found");
            return false;
        }
        if (rtc.lostPower())
        {
            Logger::log(Logger::ErrorLevel::WARN, "RTC lost power chance battery");
            return false;
        }
        DateTime t = rtc.now();
        if (!t.isValid() || t.year() < MIN_VALID_YEAR)
        {
            char msg[32] = {};
            snprintf(msg, sizeof(msg), "rtc year %d invalid", t.year());
            Logger::log(Logger::ErrorLevel::WARN, msg);
            return false;
        }
        timeval tv = {static_cast<time_t>(t.unixtime()), 0};
        settimeofday(&tv, nullptr);
        valid = true;
        char msg[64] = {};
        snprintf(msg, sizeof(msg), "time set from RTC: %04d-%02d-%02d %02d:%02d:%02d UTC",
                 t.year(), t.month(), t.day(), t.hour(), t.minute(), t.second());
        Logger::log(Logger::ErrorLevel::MESSAGE, msg);
        return true;
    }

    void startNtp()
    {
        sntp_set_sync_interval(NTP_INTERVAL_MS);
        configTzTime(CET_TZ, NTP_SERVER);
    }

    bool isValid() { return valid; }

    void update()
    {
        if (sntp_get_sync_status() != SNTP_SYNC_STATUS_COMPLETED)
            return;
        const time_t now = time(nullptr);
        rtc.adjust(DateTime(static_cast<uint32_t>(now)));
        valid = true;
        tm local = {};
        localtime_r(&now, &local);
        char msg[96] = {};
        snprintf(msg, sizeof(msg), "time set by NTP, RTC updated: %04d-%02d-%02d %02d:%02d:%02d local",
                 local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                 local.tm_hour, local.tm_min, local.tm_sec);
        Logger::log(Logger::ErrorLevel::MESSAGE, msg);
    }
}