#pragma once
#include <time.h>
#include <stdint.h>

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
    /** Sets the time zone (POSIX TZ text, e.g. from System) and the system time from the RTC. */
    bool init(const char *timeZone);
    /** (Re)starts SNTP with this server; the name is copied, the caller's buffer may go away. */
    void startNtp(const char *server);
    bool isValid();
    void update(unsigned long now);

    bool getUtc(time_t &utc);
    bool getLocal(Time &local);
    bool setLocal(const Time &local);
    void utcToLocal(time_t utc, Time &local);
    bool localToUtc(const Time &local, time_t &utc);

}
