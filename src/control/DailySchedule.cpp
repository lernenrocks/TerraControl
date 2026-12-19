#include "control/DailySchedule.h"

#include <cmath>
#include <new>
#include <utility>

namespace
{
    bool isValid(const ScheduleEntry &entry)
    {
        if (entry.startSeconds >= SECONDS_PER_DAY)
            return false;
        if (!std::isfinite(entry.threshold))
            return false;
        switch (entry.behavior)
        {
        case ScheduleEntry::Behavior::POWER_ON:
        case ScheduleEntry::Behavior::POWER_OFF:
        case ScheduleEntry::Behavior::ON_DEMAND:
            return true;
        }
        return false; // a value cast in from outside the three known ones
    }
}

EntryList::~EntryList()
{
    ScheduleEntry *cur = head;
    while (cur != nullptr)
    {
        ScheduleEntry *next = cur->next; // read before delete, the node is gone afterwards
        delete cur;
        cur = next;
    }
}

bool EntryList::put(const ScheduleEntry &entry)
{
    if (!isValid(entry))
        return false;

    // Find the insertion point: cur is the first entry starting at or after entry,
    // prev the one before it (nullptr = insert at the front).
    ScheduleEntry *prev = nullptr;
    ScheduleEntry *cur = head;
    while (cur != nullptr && cur->startSeconds < entry.startSeconds)
    {
        prev = cur;
        cur = cur->next;
    }

    // Same start time: overwrite the values, keep the node and its link.
    // Checked before the limit, so a full list can still change its entries.
    if (cur != nullptr && cur->startSeconds == entry.startSeconds)
    {
        cur->threshold = entry.threshold;
        cur->behavior = entry.behavior;
        return true;
    }

    if (size() >= SCHEDULE_ENTRY_MAX)
        return false;

    ScheduleEntry *node = new (std::nothrow) ScheduleEntry(entry); // copies all fields, next included
    if (node == nullptr)
        return false;

    node->next = cur; // never keep the caller's next
    if (prev != nullptr)
        prev->next = node;
    else
        head = node;
    return true;
}

const ScheduleEntry *EntryList::find(uint32_t seconds) const
{
    const ScheduleEntry *match = nullptr; // last entry with startSeconds <= seconds
    const ScheduleEntry *last = nullptr;  // last entry of the day
    // Walks the whole list: last is needed for the wrap past midnight even after match is found.
    for (const ScheduleEntry *e = head; e != nullptr; e = e->next)
    {
        last = e;
        if (e->startSeconds <= seconds)
            match = e;
    }
    return match != nullptr ? match : last;
}

void EntryList::swap(EntryList &other)
{
    std::swap(head, other.head);
}

size_t EntryList::size() const
{
    size_t count = 0;
    for (const ScheduleEntry *e = head; e != nullptr; e = e->next)
        ++count;
    return count;
}
