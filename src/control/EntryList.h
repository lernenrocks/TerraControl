#pragma once

#include <cstdint>
#include <cstddef>

/**
 * @brief One entry of a DailySchedule: a state from its start time until the next entry starts,
 *        not a single action.
 */
struct ScheduleEntry
{
    /** @brief Absolute meaning: POWER_ON always means the load gets power. */
    enum class Behavior : uint8_t
    {
        POWER_ON,
        POWER_OFF,
        ON_DEMAND ///< the measurement decides
    };
    ScheduleEntry *next = nullptr;
    uint32_t startSeconds = 0; ///< second of the day in UTC
    float threshold = 0; ///< upper switching point, only used by ON_DEMAND
    Behavior behavior = Behavior::POWER_OFF;
};
/** @brief Letter of a behavior in the CSV: I = on, O = off, D = on demand. */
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
/** @brief Reverse of behaviorToCode(), false for an unknown letter. */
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

constexpr  size_t SCHEDULE_ENTRY_MAX = 50;  ///< RAM: 32 bytes per entry on the heap, 40 full lists have to fit next to WiFi
constexpr  uint32_t SECONDS_PER_DAY = 86400;
constexpr char SCHEDULE_CSV_VERSION[] = "v1\n";
constexpr size_t SCHEDULE_CSV_VERSION_LEN = sizeof(SCHEDULE_CSV_VERSION)-1; ///< without \0
constexpr size_t SCHEDULE_CSV_MAX = SCHEDULE_CSV_VERSION_LEN + SCHEDULE_ENTRY_MAX * 21 + 1;

/**
 * @brief Sorted, singly linked list of the entries of one day. Owns its nodes.
 *
 * A list instead of an array: only as much memory as needed, and a failed allocation is reported
 * instead of restarting the ESP32. Not thread-safe, the owner protects it.
 */
class EntryList
{
public:
    EntryList() = default;
    ~EntryList(); ///< frees every node
    EntryList(const EntryList &) = delete;
    EntryList &operator=(const EntryList &) = delete;

    /**
     * @brief Inserts a copy of entry sorted by startSeconds. false (list unchanged): invalid
     * values, an entry with the same startSeconds exists, list full or no memory.
     */
    bool put(const ScheduleEntry &entry);
    /**
     * @brief The entry in force at the given second of the day: the last entry starting at
     * or before it, otherwise the last entry of the day (runs on past midnight).
     * nullptr: list empty.
     */
    const ScheduleEntry *find(uint32_t seconds) const;
    /** @brief Exchanges the whole content of both lists (only the head pointers), cannot fail. */
    void swap(EntryList &other);
    size_t size() const;

    /**
     * @brief Writes "v1" and one line "start second,behavior,threshold" per entry.
     * @param len SCHEDULE_CSV_MAX is enough for a full list
     * @return false if the buffer is too small
     */
    bool toCsv(char *buffer, size_t len) const;
    /**
     * @brief Reads the format of toCsv(). Additional columns of newer versions are ignored.
     * @return false if this list is not empty or the text is invalid - the list may then hold some of
     *         the entries, so read into a new list and swap() it on success
     */
    bool fromCsv(const char *csv);

private:
    ScheduleEntry *head = nullptr;
};