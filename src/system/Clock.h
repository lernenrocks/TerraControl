#pragma once
#include <time.h>
#include <stdint.h>

/**
 * @brief Time of the MainUnit from the RTC (DS3231) and NTP.
 *
 * System time, RTC and schedules run in UTC, local time is only for input and output.
 * The time is valid after a plausible RTC reading, an NTP answer or setLocal().
 * The RTC is only accessed from init() and update() (loop task).
 */
namespace Clock
{
    enum class Weekday : uint8_t
    {
        MONDAY = 1,
        TUESDAY,
        WEDNESDAY,
        THURSDAY,
        FRIDAY,
        SATURDAY,
        SUNDAY // ISO 8601: Monday = 1
    };
    /** @brief Local calendar time with natural values (month 1-12). */
    struct Time
    {
        uint16_t year;
        uint8_t month;
        uint8_t day;
        uint8_t hour;
        uint8_t minute;
        uint8_t second;
        Weekday weekday;
    };
    /**
     * @brief Sets the time zone and takes the system time from the RTC. Call it after System::init().
     * @param timeZone POSIX TZ text, copied
     * @return false if the RTC has no usable time
     */
    bool init(const char *timeZone);
    /**
     * @brief (Re)starts NTP, one request per day.
     * @param server host name or IP, copied
     */
    void startNtp(const char *server);
    bool isValid();
    /**
     * @brief Call it from every loop(): takes over NTP answers, writes the RTC and once per hour sets the
     *        system time from the RTC (more accurate than the ESP32).
     */
    void update(unsigned long now);

    /** @brief false while the time is not valid. */
    bool getUtc(time_t &utc);
    /** @brief false while the time is not valid, local is untouched then. */
    bool getLocal(Time &local);
    /** @brief Sets the clock by hand (operation without router). false for an invalid date or a past year. */
    bool setLocal(const Time &local);
    void utcToLocal(time_t utc, Time &local);
    /** @brief false for a date that does not exist (e.g. 31.02.). */
    bool localToUtc(const Time &local, time_t &utc);

}
