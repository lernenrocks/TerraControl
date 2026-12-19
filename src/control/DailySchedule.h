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

constexpr const size_t SCHEDULE_ENTRY_MAX = 100;
constexpr const uint32_t SECONDS_PER_DAY = 86400;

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

private:
    ScheduleEntry *head = nullptr;
};