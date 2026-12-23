#pragma once

#include <cstdint>
#include <cstddef>

struct ScheduleEntry
{
    enum class Behavior : uint8_t
    {
        POWER_ON,
        POWER_OFF,
        ON_DEMAND
    };
    ScheduleEntry *next = nullptr;
    uint32_t startSeconds = 0;
    float threshold = 0;
    Behavior behavior = Behavior::POWER_OFF;
};
constexpr char behaviorToCode(ScheduleEntry::Behavior behavior)
{
    switch (behavior)
    {
    case ScheduleEntry::Behavior::POWER_ON:
        return 'I';
    case ScheduleEntry::Behavior::POWER_OFF:
        return 'O';
    case ScheduleEntry::Behavior::ON_DEMAND:
        return 'D';
    }
    return '?';
}
constexpr bool behaviorFromCode(char code, ScheduleEntry::Behavior &behavior)
{
    switch (code)
    {
    case 'I':
        behavior = ScheduleEntry::Behavior::POWER_ON;
        return true;
    case 'O':
        behavior = ScheduleEntry::Behavior::POWER_OFF;
        return true;
    case 'D':
        behavior = ScheduleEntry::Behavior::ON_DEMAND;
        return true;
    }
    return false;
}

constexpr  size_t SCHEDULE_ENTRY_MAX = 50;  // RAM: 32 bytes per entry on the heap, 40 full lists have to fit next to WiFi
constexpr  uint32_t SECONDS_PER_DAY = 86400;
constexpr char SCHEDULE_CSV_VERSION[] = "v1\n";
constexpr size_t SCHEDULE_CSV_VERSION_LEN = sizeof(SCHEDULE_CSV_VERSION)-1; //without \0
constexpr size_t SCHEDULE_CSV_MAX = SCHEDULE_CSV_VERSION_LEN + SCHEDULE_ENTRY_MAX * 21 + 1;

class EntryList
{
public:
    EntryList() = default;
    ~EntryList(); // frees every node
    EntryList(const EntryList &) = delete;
    EntryList &operator=(const EntryList &) = delete;

    // Inserts a copy of entry sorted by startSeconds. false (list unchanged): invalid
    // values, an entry with the same startSeconds exists, list full or no memory.
    bool put(const ScheduleEntry &entry);
    // The entry in force at the given second of the day: the last entry starting at
    // or before it, otherwise the last entry of the day (runs on past midnight).
    // nullptr: list empty.
    const ScheduleEntry *find(uint32_t seconds) const;
    // Exchanges the whole content of both lists (only the head pointers), cannot fail.
    void swap(EntryList &other);
    size_t size() const;

    bool toCsv(char *buffer, size_t len) const;
    bool fromCsv(const char *csv);

private:
    ScheduleEntry *head = nullptr;
};