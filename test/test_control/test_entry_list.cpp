/**
 * @file test_entry_list.cpp
 * @brief Unit tests for EntryList (sorted entries of a DailySchedule)
 */
#include <gtest/gtest.h>
#include <cmath>
#include "control/DailySchedule.h"

namespace
{
    using Behavior = ScheduleEntry::Behavior;

    constexpr uint32_t H = 3600; // seconds per hour

    ScheduleEntry entry(uint32_t startSeconds, Behavior behavior, float threshold = 0)
    {
        ScheduleEntry e;
        e.startSeconds = startSeconds;
        e.behavior = behavior;
        e.threshold = threshold;
        return e;
    }

    // 08:00 POWER_ON, 12:00 ON_DEMAND (30), 20:00 POWER_OFF, inserted out of order
    // (back first, then front, then middle) - the find() tests check the order
    void fillDay(EntryList &list)
    {
        ASSERT_TRUE(list.put(entry(20 * H, Behavior::POWER_OFF)));
        ASSERT_TRUE(list.put(entry(8 * H, Behavior::POWER_ON)));
        ASSERT_TRUE(list.put(entry(12 * H, Behavior::ON_DEMAND, 30)));
    }
}

TEST(EntryList, EmptyListFindsNothing)
{
    EntryList list;
    EXPECT_EQ(list.size(), 0u);
    EXPECT_EQ(list.find(0), nullptr);
    EXPECT_EQ(list.find(12 * H), nullptr);
}

TEST(EntryList, FindReturnsLastEntryAtOrBefore)
{
    EntryList list;
    fillDay(list);
    EXPECT_EQ(list.find(9 * H)->startSeconds, 8 * H);
    EXPECT_EQ(list.find(12 * H - 1)->startSeconds, 8 * H);
    EXPECT_EQ(list.find(12 * H)->startSeconds, 12 * H); // equal counts
    EXPECT_EQ(list.find(23 * H)->startSeconds, 20 * H);
}

TEST(EntryList, FindWrapsPastMidnight)
{
    EntryList list;
    fillDay(list);
    EXPECT_EQ(list.find(0)->startSeconds, 20 * H);
    EXPECT_EQ(list.find(3 * H)->startSeconds, 20 * H);
    EXPECT_EQ(list.find(8 * H - 1)->startSeconds, 20 * H);
}

TEST(EntryList, SameStartTimeOverwrites)
{
    EntryList list;
    fillDay(list);
    ASSERT_TRUE(list.put(entry(12 * H, Behavior::POWER_OFF, 25)));
    EXPECT_EQ(list.size(), 3u);
    const ScheduleEntry *e = list.find(12 * H);
    EXPECT_EQ(e->behavior, Behavior::POWER_OFF);
    EXPECT_FLOAT_EQ(e->threshold, 25);
    EXPECT_EQ(list.find(20 * H)->startSeconds, 20 * H); // link behind it intact
}

TEST(EntryList, CallersNextIsIgnored)
{
    EntryList list;
    ScheduleEntry stray;
    ScheduleEntry e = entry(8 * H, Behavior::POWER_ON);
    e.next = &stray; // must not end up in the list
    ASSERT_TRUE(list.put(e));
    EXPECT_EQ(list.size(), 1u);
    EXPECT_EQ(list.find(8 * H)->next, nullptr);
}

TEST(EntryList, RejectsStartOutsideTheDay)
{
    EntryList list;
    EXPECT_FALSE(list.put(entry(SECONDS_PER_DAY, Behavior::POWER_ON)));
    EXPECT_TRUE(list.put(entry(SECONDS_PER_DAY - 1, Behavior::POWER_ON)));
    EXPECT_EQ(list.size(), 1u);
}

TEST(EntryList, RejectsNonFiniteThreshold)
{
    EntryList list;
    EXPECT_FALSE(list.put(entry(0, Behavior::ON_DEMAND, NAN)));
    EXPECT_FALSE(list.put(entry(0, Behavior::ON_DEMAND, INFINITY)));
    EXPECT_FALSE(list.put(entry(0, Behavior::ON_DEMAND, -INFINITY)));
    EXPECT_EQ(list.size(), 0u);
}

TEST(EntryList, RejectsUnknownBehavior)
{
    EntryList list;
    EXPECT_FALSE(list.put(entry(0, static_cast<Behavior>(3))));
    EXPECT_EQ(list.size(), 0u);
}

TEST(EntryList, RejectsNewEntryWhenFullButStillOverwrites)
{
    EntryList list;
    for (uint32_t i = 0; i < SCHEDULE_ENTRY_MAX; ++i)
        ASSERT_TRUE(list.put(entry(i * 60, Behavior::POWER_ON)));
    EXPECT_EQ(list.size(), SCHEDULE_ENTRY_MAX);
    EXPECT_FALSE(list.put(entry(23 * H, Behavior::POWER_ON)));
    EXPECT_TRUE(list.put(entry(60, Behavior::POWER_OFF)));
    EXPECT_EQ(list.size(), SCHEDULE_ENTRY_MAX);
    EXPECT_EQ(list.find(60)->behavior, Behavior::POWER_OFF);
}

TEST(EntryList, SwapExchangesContent)
{
    EntryList current;
    fillDay(current);
    EntryList fresh;
    ASSERT_TRUE(fresh.put(entry(6 * H, Behavior::POWER_ON)));

    current.swap(fresh);

    EXPECT_EQ(current.size(), 1u);
    EXPECT_EQ(current.find(12 * H)->startSeconds, 6 * H);
    EXPECT_EQ(fresh.size(), 3u); // old content, freed by fresh's destructor
}
