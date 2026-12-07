#include "system/Clock.h"
#include "common/Logger.h"
#include <Wire.h>
#include <RTClib.h>
#include <sys/time.h>
#include <atomic>
#include <optional>
#include <esp_sntp.h>

// time_t must be 64 bit, otherwise every time calculation overflows on 19.01.2038.
// Arduino core 2.x had 32 bit; this stops the build if a framework with 32 bit ever comes back.
static_assert(sizeof(time_t) == 8, "time_t must be 64 bit (2038 overflow)");

namespace
{
    RTC_DS3231 rtc;
    std::atomic<bool> valid{false};
    std::atomic<bool> rtcNeedsWrite{false};
    constexpr const uint32_t MIN_VALID_YEAR = 2026;
    constexpr const long NTP_INTERVAL_MS = 60UL * 60 * 24 * 1000;
    constexpr unsigned long RTC_SYNC_MS = 60UL * 60 * 1000; // 1 h
    constexpr size_t TEXT_LEN = 64;                         // time zone and NTP server, same size as in System

    // Own copies: SNTP keeps only the pointer to the server name (sntp_setservername()),
    // configTzTime() needs the time zone again. Caller buffers on the stack would be gone.
    char timeZoneText[TEXT_LEN] = {};
    char ntpServer[TEXT_LEN] = {};

    // ---------- direct register access to the DS3231 ----------
    // Reading goes past RTClib: its read functions ignore I2C errors and then return uninitialised
    // bytes (read in RTClib.cpp) - a failed read could look like a lost power or a wrong time.
    // Same approach as ESPHome: on an I2C error log a [WARN] and use nothing (decided 2026-12-06).
    // Writing still uses rtc.adjust() (also without error check) - writeRtc() confirms it by
    // reading back instead.
    constexpr uint8_t DS3231_ADDRESS = 0x68;   // fixed I2C address of the chip
    constexpr uint8_t DS3231_TIME = 0x00;      // 7 registers: second, minute, hour, weekday, day, month, year
    constexpr uint8_t DS3231_STATUSREG = 0x0F; // status register
    constexpr uint8_t DS3231_OSF = 0x80;       // bit 7: oscillator stopped (power lost), cleared by adjust()
    constexpr int64_t RTC_WRITE_TOLERANCE_S = 2; // read back may tick over by a second

    // The DS3231 stores numbers as BCD: one decimal digit per 4 bits, 0x45 means 45.
    uint8_t bcdToBin(uint8_t bcd) { return (bcd >> 4) * 10 + (bcd & 0x0F); }

    // Reads len registers starting at reg into buffer. false + [WARN] on any I2C error,
    // buffer is then untouched. An I2C read has two steps: send the register number
    // (endTransmission() returns 0 on success), then fetch the bytes (requestFrom() returns
    // how many arrived).
    bool readRtc(uint8_t reg, uint8_t *buffer, uint8_t len)
    {
        Wire.beginTransmission(DS3231_ADDRESS);
        Wire.write(reg);
        const uint8_t error = Wire.endTransmission(); // 0 = ok
        const uint8_t received = (error == 0) ? Wire.requestFrom(DS3231_ADDRESS, len) : 0;
        if (error != 0 || received != len)
        {
            char msg[72] = {};
            snprintf(msg, sizeof(msg), "RTC read failed: register 0x%02X, I2C error %u, received %u of %u",
                     reg, error, received, len);
            Logger::log(Logger::ErrorLevel::WARN, msg);
            return false;
        }
        for (uint8_t i = 0; i < len; i++)
            buffer[i] = static_cast<uint8_t>(Wire.read());
        return true;
    }

    // Reads and decodes the RTC time (UTC). Empty on an I2C error (readRtc() has logged it).
    // No plausibility check here - the callers decide what is plausible.
    // std::optional ("a DateTime or nothing") instead of bool + out parameter: assigning to an
    // existing DateTime (t = DateTime(...)) is deprecated for RTClib's class on the new compiler,
    // returning a new one is not.
    std::optional<DateTime> readRtcTime()
    {
        uint8_t raw[7] = {};
        if (!readRtc(DS3231_TIME, raw, sizeof(raw)))
            return std::nullopt;
        // decoded like RTClib's now(): 24 h mode (adjust() writes it, & 0x3F drops the 12/24 h bit),
        // month without the century bit (& 0x7F), weekday (raw[3]) not needed - DateTime computes it
        return DateTime(2000 + bcdToBin(raw[6]), bcdToBin(raw[5] & 0x7F), bcdToBin(raw[4]),
                        bcdToBin(raw[2] & 0x3F), bcdToBin(raw[1]), bcdToBin(raw[0] & 0x7F));
    }

    // Writes the current system time to the RTC and confirms it by reading back:
    // the time must match (within RTC_WRITE_TOLERANCE_S) and OSF must be cleared.
    // false = not confirmed (I2C error or wrong content), the caller retries later.
    bool writeRtc()
    {
        const time_t utc = time(nullptr);
        rtc.adjust(DateTime(static_cast<uint32_t>(utc))); // writes the time and clears OSF
        const std::optional<DateTime> t = readRtcTime();
        uint8_t status = 0;
        if (!t || !readRtc(DS3231_STATUSREG, &status, 1)) // !t: no time read
            return false; // readRtc() has logged the I2C error
        // int64_t: the difference of two unsigned/32-bit values may be negative
        const int64_t diff = static_cast<int64_t>(t->unixtime()) - static_cast<int64_t>(utc);
        if (diff < -RTC_WRITE_TOLERANCE_S || diff > RTC_WRITE_TOLERANCE_S || (status & DS3231_OSF))
        {
            Logger::log(Logger::ErrorLevel::WARN, "RTC write not confirmed");
            return false;
        }
        return true;
    }

    // RTC -> system time: at boot (from init()) and hourly (from update()), because the RTC runs
    // more accurately than the ESP32's own clock. Rejects the RTC time after a power loss (OSF set),
    // on an I2C error and if it is implausible.
    bool syncRtc()
    {
        uint8_t status = 0;
        if (!readRtc(DS3231_STATUSREG, &status, 1))
            return false;
        if (status & DS3231_OSF)
        {
            Logger::log(Logger::ErrorLevel::ERROR, "RTC lost power change battery");
            return false;
        }
        const std::optional<DateTime> rtcTime = readRtcTime();
        if (!rtcTime)
            return false;
        const DateTime &t = *rtcTime; // * gives the DateTime inside the optional
        if (!t.isValid() || t.year() < MIN_VALID_YEAR)
        {
            char msg[32] = {};
            snprintf(msg, sizeof(msg), "rtc year %d invalid", t.year());
            Logger::log(Logger::ErrorLevel::WARN, msg);
            return false;
        }
        timeval tv = {static_cast<time_t>(t.unixtime()), 0};
        settimeofday(&tv, nullptr);
        if (!valid) // log only the change from invalid to valid, not every hourly sync
        {
            char msg[64] = {};
            snprintf(msg, sizeof(msg), "time set from RTC: %04d-%02d-%02d %02d:%02d:%02d UTC",
                     t.year(), t.month(), t.day(), t.hour(), t.minute(), t.second());
            Logger::log(Logger::ErrorLevel::MESSAGE, msg);
        }
        valid = true;
        return true;
    }
}

namespace Clock
{
    bool init(const char *timeZone)
    {
        if (strlcpy(timeZoneText, timeZone, sizeof(timeZoneText)) >= sizeof(timeZoneText))
        {
            Logger::log(Logger::ErrorLevel::WARN, "time zone too long, using UTC");
            timeZoneText[0] = '\0';
        }
        setenv("TZ", timeZoneText, 1); // empty text -> UTC
        tzset();
        Wire.begin(I2C_SDA, I2C_SCL);
        if (!rtc.begin(&Wire))
        {
            Logger::log(Logger::ErrorLevel::WARN, "RTC not found");
            return false;
        }

        return syncRtc();
    }

    void startNtp(const char *server)
    {
        // stop first: SNTP may read ntpServer at any time while it runs
        if (esp_sntp_enabled())
            esp_sntp_stop();
        if (strlcpy(ntpServer, server, sizeof(ntpServer)) >= sizeof(ntpServer))
        {
            Logger::log(Logger::ErrorLevel::WARN, "NTP server name too long, NTP not started");
            return;
        }
        esp_sntp_set_sync_interval(NTP_INTERVAL_MS);
        configTzTime(timeZoneText, ntpServer);
    }

    bool isValid() { return valid; }

    // Called from loop() (Core 1) on every pass. Three jobs:
    // 1. NTP answer arrived -> system time is valid, RTC must be written
    // 2. RTC write pending (after NTP or setLocal()) -> write and confirm
    // 3. hourly: RTC -> system time (syncRtc())
    void update(unsigned long now)
    {
        // 1. SNTP sets the system time itself; COMPLETED is reported once per answer
        if (esp_sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED)
        {
            const time_t utc = time(nullptr);
            rtcNeedsWrite = true; // written in step 2 - one write path for NTP and setLocal()
            if (!valid) // log only the change from invalid to valid, not every daily sync
            {
                tm local = {};
                localtime_r(&utc, &local);
                char msg[96] = {};
                snprintf(msg, sizeof(msg), "time set by NTP: %04d-%02d-%02d %02d:%02d:%02d local",
                         local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                         local.tm_hour, local.tm_min, local.tm_sec);
                Logger::log(Logger::ErrorLevel::MESSAGE, msg);
            }
            valid = true;
        }

        static unsigned long lastRtcSync = 0; // first hourly sync 1 h after boot (init() did the boot sync)
        static bool writeFailed = false;      // last write not confirmed
        const bool due = now - lastRtcSync >= RTC_SYNC_MS;

        // 2. Write at once when a new time is pending. After a failed write retry only hourly,
        // not on every loop pass: with a missing RTC each attempt waits for the I2C timeout and
        // logs a [WARN] - that would block the controller tick and flood the log.
        if (rtcNeedsWrite && (!writeFailed || due))
        {
            // cleared before writing: if setLocal() (later on Core 0, ApiWorker) sets a new time
            // during writeRtc(), the flag is true again and the new time is written next pass
            rtcNeedsWrite = false;
            writeFailed = !writeRtc();
            if (writeFailed)
                rtcNeedsWrite = true;
        }

        // 3. Hourly RTC -> system time, but not while a write is pending: the RTC still holds the
        // old time and would overwrite the new one (e.g. a manually set time would be lost).
        if (due)
        {
            lastRtcSync = now;
            if (!rtcNeedsWrite)
                syncRtc();
        }
    }
    bool getUtc(time_t &utc)
    {
        utc = time(nullptr);
        return valid;
    }
    bool getLocal(Time &local)
    {
        time_t utc = 0;
        if (getUtc(utc))
        {
            utcToLocal(utc, local);
            return true;
        }
        return false;
    }
    bool setLocal(const Time &local)
    {
        time_t utc = 0;
        if (!localToUtc(local, utc))
        {
            Logger::log(Logger::ErrorLevel::WARN, "invalid local time");
            return false;
        }
        if (local.year < MIN_VALID_YEAR)
        {
            char msg[32] = {};
            snprintf(msg, sizeof(msg), "time rejected year %u", local.year);
            Logger::log(Logger::ErrorLevel::WARN, msg);
            return false;
        }
        timeval tv = {utc, 0};
        settimeofday(&tv, nullptr);
        valid = true;
        rtcNeedsWrite = true;
        char msg[64] = {};
        snprintf(msg, sizeof(msg), "time set manually: %04u-%02u-%02u %02u:%02u:%02u local",
                 local.year, local.month, local.day, local.hour, local.minute, local.second);
        Logger::log(Logger::ErrorLevel::MESSAGE, msg);
        return true;
    }
    void utcToLocal(time_t utc, Time &local)
    {
        tm t = {};
        localtime_r(&utc, &t);
        local.year = t.tm_year + 1900;
        local.month = t.tm_mon + 1;
        local.day = t.tm_mday;
        local.hour = t.tm_hour;
        local.minute = t.tm_min;
        local.second = t.tm_sec;
        local.weekday = static_cast<Weekday>(t.tm_wday == 0 ? 7 : t.tm_wday);
    }
    bool localToUtc(const Time &local, time_t &utc)
    {
        // natural values; uint8_t cannot be negative, so only the upper bounds for hour/minute/second
        if (local.month < 1 || local.month > 12 || local.day < 1 || local.day > 31 ||
            local.hour > 23 || local.minute > 59 || local.second > 59)
            return false;
        tm t = {};
        t.tm_year = local.year - 1900;
        t.tm_mon = local.month - 1;
        t.tm_mday = local.day;
        t.tm_hour = local.hour;
        t.tm_min = local.minute;
        t.tm_sec = local.second;
        t.tm_isdst = -1; // let the time zone rules decide on daylight saving time
        const time_t result = mktime(&t);
        if (result == -1) // not representable (32-bit time_t: after 2038)
            return false;
        // mktime() silently normalises (31.02. -> 03.03.): a changed date means invalid input.
        // Hour/minute are not compared: in the spring gap mktime() shifts them (02:30 -> 03:30).
        if (t.tm_year + 1900 != local.year || t.tm_mon + 1 != local.month || t.tm_mday != local.day)
            return false;
        utc = result;
        return true;
    }
}