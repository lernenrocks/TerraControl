/**
 * @file test_entry_list.cpp
 * @brief Unit tests for EntryList (sorted entries of a DailySchedule)
 */
#include <gtest/gtest.h>
#include <cmath>
#include <cstring>
#include <vector>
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

TEST(EntryList, RejectsDuplicateStartTime)
{
    EntryList list;
    fillDay(list);
    EXPECT_FALSE(list.put(entry(12 * H, Behavior::POWER_OFF, 25)));
    EXPECT_EQ(list.size(), 3u);
    const ScheduleEntry *e = list.find(12 * H);
    EXPECT_EQ(e->behavior, Behavior::ON_DEMAND); // existing entry unchanged
    EXPECT_FLOAT_EQ(e->threshold, 30);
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

TEST(EntryList, RejectsNewEntryWhenFull)
{
    EntryList list;
    for (uint32_t i = 0; i < SCHEDULE_ENTRY_MAX; ++i)
        ASSERT_TRUE(list.put(entry(i * 60, Behavior::POWER_ON)));
    EXPECT_EQ(list.size(), SCHEDULE_ENTRY_MAX);
    EXPECT_FALSE(list.put(entry(23 * H, Behavior::POWER_ON)));
    EXPECT_EQ(list.size(), SCHEDULE_ENTRY_MAX);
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

TEST(EntryListCsv, WritesVersionAndSortedEntries)
{
    EntryList list;
    fillDay(list);
    char csv[SCHEDULE_CSV_MAX];
    ASSERT_TRUE(list.toCsv(csv, sizeof(csv)));
    EXPECT_STREQ(csv, "v1\n28800,I,0\n43200,D,30\n72000,O,0\n");
}

TEST(EntryListCsv, EmptyListWritesOnlyVersion)
{
    EntryList list;
    char csv[SCHEDULE_CSV_MAX];
    ASSERT_TRUE(list.toCsv(csv, sizeof(csv)));
    EXPECT_STREQ(csv, "v1\n");
}

// The longest possible content must fit into SCHEDULE_CSV_MAX.
TEST(EntryListCsv, FullListWithLongestLinesFits)
{
    EntryList list;
    for (uint32_t i = 0; i < SCHEDULE_ENTRY_MAX; ++i)
        ASSERT_TRUE(list.put(entry(SECONDS_PER_DAY - 1 - i, Behavior::ON_DEMAND, -1.23457e-06f)));
    char csv[SCHEDULE_CSV_MAX];
    ASSERT_TRUE(list.toCsv(csv, sizeof(csv)));
    EXPECT_EQ(strlen(csv), SCHEDULE_CSV_MAX - 1);
}

// Every buffer size from 0 up: false until the text and its '\0' fit, and never a
// write behind the given size.
TEST(EntryListCsv, TooSmallBufferIsRejectedWithoutOverrun)
{
    EntryList list;
    fillDay(list);
    const size_t needed = strlen("v1\n28800,I,0\n43200,D,30\n72000,O,0\n") + 1;
    for (size_t len = 0; len <= needed; ++len)
    {
        std::vector<char> buffer(needed + 64, '#');
        EXPECT_EQ(list.toCsv(buffer.data(), len), len == needed) << "len " << len;
        for (size_t i = len; i < buffer.size(); ++i)
            ASSERT_EQ(buffer[i], '#') << "len " << len << ", wrote at " << i;
    }
}

TEST(EntryListCsv, ReadsBackWhatToCsvWrote)
{
    EntryList list;
    ASSERT_TRUE(list.fromCsv("v1\n28800,I,0\n43200,D,28.5\n72000,O,0\n"));
    ASSERT_EQ(list.size(), 3u);
    EXPECT_EQ(list.find(8 * H)->startSeconds, 8 * H);
    EXPECT_EQ(list.find(8 * H)->behavior, Behavior::POWER_ON);
    EXPECT_EQ(list.find(12 * H)->behavior, Behavior::ON_DEMAND);
    EXPECT_FLOAT_EQ(list.find(12 * H)->threshold, 28.5f);
    EXPECT_EQ(list.find(20 * H)->behavior, Behavior::POWER_OFF);

    char csv[SCHEDULE_CSV_MAX];
    ASSERT_TRUE(list.toCsv(csv, sizeof(csv)));
    EXPECT_STREQ(csv, "v1\n28800,I,0\n43200,D,28.5\n72000,O,0\n");
}

TEST(EntryListCsv, OnlyVersionIsAnEmptyList)
{
    EntryList list;
    EXPECT_TRUE(list.fromCsv("v1\n"));
    EXPECT_EQ(list.size(), 0u);
}

// Columns added by a later firmware are skipped.
TEST(EntryListCsv, ExtraColumnsAreSkipped)
{
    EntryList list;
    ASSERT_TRUE(list.fromCsv("v1\n28800,I,0,1,abc\n43200,D,30\n"));
    EXPECT_EQ(list.size(), 2u);
}

TEST(EntryListCsv, FilledListIsRejectedUnchanged)
{
    EntryList list;
    fillDay(list);
    EXPECT_FALSE(list.fromCsv("v1\n3600,I,0\n"));
    EXPECT_EQ(list.size(), 3u);
}

TEST(EntryListCsv, BrokenTextIsRejected)
{
    const char *broken[] = {
        "",                          // nothing stored
        "v2\n28800,I,0\n",           // unknown version
        "v1",                        // version without line break
        "28800,I,0\n",               // version missing
        "v1\n,I,0\n",                // no start time
        "v1\n-5,I,0\n",              // negative start time
        "v1\nabc,I,0\n",             // letters instead of a number
        "v1\n86400,I,0\n",           // outside the day
        "v1\n4294967296,I,0\n",      // does not fit into uint32_t
        "v1\n28800\n",               // columns missing
        "v1\n28800,I\n",             // threshold column missing
        "v1\n28800,X,0\n",           // unknown letter
        "v1\n28800,i,0\n",           // lower case
        "v1\n28800,IO,0\n",          // two letters
        "v1\n28800,,0\n",            // no letter
        "v1\n28800,D,\n",            // no threshold
        "v1\n28800,D,\n43200,D,30\n", // strtof skips the line break and reads 43200
        "v1\n28800,D,3x\n",          // letters behind the threshold
        "v1\n28800,D,nan\n",         // strtof accepts nan and inf, put() does not
        "v1\n28800,D,inf\n",
        "v1\n28800,I,0\n28800,O,0\n", // same start time twice
        "v1\n28800,D,3",             // cut off: could have been 30
        "v1\n28800,I,0\n\n",         // empty line
    };
    for (const char *csv : broken)
    {
        EntryList list;
        EXPECT_FALSE(list.fromCsv(csv)) << "accepted: \"" << csv << "\"";
    }
}
