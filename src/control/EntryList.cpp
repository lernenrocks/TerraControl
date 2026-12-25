#include "control/EntryList.h"

#include <cmath>
#include <new>
#include <utility>
#include <cstdio>
#include <cinttypes>
#include <cstdlib>
#include <cstring>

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
    bool startsNumber(char c)
    {
        return (c >= '0' && c <= '9') || c == '-';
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

    // Same start time: rejected, the list stays unchanged. The readers always fill a
    // new, empty list, so a duplicate can only come from faulty input.
    if (cur != nullptr && cur->startSeconds == entry.startSeconds)
        return false;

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
bool EntryList::toCsv(char *buffer, size_t len) const
{
    size_t pos = 0;
    int written = snprintf(buffer + pos, len - pos, SCHEDULE_CSV_VERSION);
    if (written < 0 || static_cast<size_t>(written) >= len - pos)
        return false;
    pos += written;
    ScheduleEntry *entry = EntryList::head;
    while (entry)
    {
        written = snprintf(buffer + pos, len - pos, "%" PRIu32 ",%c,%g\n", entry->startSeconds, behaviorToCode(entry->behavior), entry->threshold);
        if (written < 0 || static_cast<size_t>(written) >= len - pos)
            return false;
        pos += written;
        entry = entry->next;
    }
    return true;
}
bool EntryList::fromCsv(const char *csv)
{
    if(head)
        return false;
    if(strncmp(csv,SCHEDULE_CSV_VERSION,SCHEDULE_CSV_VERSION_LEN)!=0)
        return false;
    const char *pos = csv +SCHEDULE_CSV_VERSION_LEN;
    while (*pos != '\0')
    {
        ScheduleEntry entry;
        char *numberEnd;
        //csv example "v1\n28000,D,20\n36000,D,30\n48000,I,0\n" (start second, behavior, threshold)
        // column 1: start second
        if(!startsNumber(*pos))
            return false;
        unsigned long seconds = strtoul(pos, &numberEnd,10);
        if(*numberEnd != ','|| seconds >= SECONDS_PER_DAY)
            return false;
        entry.startSeconds=seconds;
        pos = numberEnd +1;

        //column 2 behavior
        if(!behaviorFromCode(*pos, entry.behavior) ||pos[1]!=',' )
            return false;
        pos +=2;

        //column 3 threshold
        if(!startsNumber(*pos))
            return false;
        entry.threshold = strtof(pos,&numberEnd);
        if(*numberEnd != ',' && *numberEnd != '\n') // comma: more columns of a newer version follow
            return false;
        if(!put(entry))
            return false;

        // skip columns added by newer versions by jumping to next line
        pos = strchr(numberEnd, '\n');
        if(!pos)
            return false;
        pos++;
    }
    return true;
}