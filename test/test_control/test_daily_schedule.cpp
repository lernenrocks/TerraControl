/**
 * @file test_daily_schedule.cpp
 * @brief Unit tests for DailySchedule: decision from time, value and state; storing in the NVS
 */

#include <gtest/gtest.h>

#include <cmath>
#include <optional>

#include "control/DailySchedule.h"
#include "storage/NvsStorage.h"
#include "FakeNvs.h"

namespace
{
    using DecisionResult = DailySchedule::DecisionResult;
    constexpr uint32_t H = 3600;

    class DailyScheduleTest : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            NvsStorage::init();
            FakeNvs::store.clear();
            FakeNvs::failWrites = false;
        }
        void TearDown() override { FakeNvs::failWrites = false; }
    };

    // 08:00 on, 12:00 on demand (30, hysteresis 2), 20:00 off
    void fillDay(DailySchedule &schedule, bool activeAbove)
    {
        EntryList entries;
        ASSERT_TRUE(entries.fromCsv("v1\n28800,I,0\n43200,D,30\n72000,O,0\n"));
        ASSERT_TRUE(schedule.setNewSchedule(entries));
        ASSERT_TRUE(schedule.setHysteresis(2));
        ASSERT_TRUE(schedule.setActiveAbove(activeAbove));
    }
}

TEST_F(DailyScheduleTest, EmptyScheduleDecidesNothing)
{
    DailySchedule schedule(3, 0);
    EXPECT_EQ(schedule.decide(12 * H, 25.0f, true), DecisionResult::NO_ENTRY);
}

TEST_F(DailyScheduleTest, FixedEntriesDecideWithoutMeasurement)
{
    DailySchedule schedule(3, 0);
    fillDay(schedule, false);
    EXPECT_EQ(schedule.decide(9 * H, std::nullopt, false), DecisionResult::POWER_ON);
    EXPECT_EQ(schedule.decide(21 * H, std::nullopt, true), DecisionResult::POWER_OFF);
    EXPECT_EQ(schedule.decide(3 * H, std::nullopt, true), DecisionResult::POWER_OFF); // past midnight
}

TEST_F(DailyScheduleTest, OnDemandWithoutValidMeasurementDecidesNothing)
{
    DailySchedule schedule(3, 0);
    fillDay(schedule, false);
    for (bool isOn : {false, true})
    {
        EXPECT_EQ(schedule.decide(13 * H, std::nullopt, isOn), DecisionResult::NO_VALUE);
        EXPECT_EQ(schedule.decide(13 * H, NAN, isOn), DecisionResult::NO_VALUE);
        EXPECT_EQ(schedule.decide(13 * H, INFINITY, isOn), DecisionResult::NO_VALUE);
    }
}

TEST_F(DailyScheduleTest, OnDemandHeater)
{
    DailySchedule schedule(3, 0);
    fillDay(schedule, false);
    for (bool isOn : {false, true})
    {
        const DecisionResult unchanged = isOn ? DecisionResult::POWER_ON : DecisionResult::POWER_OFF;
        EXPECT_EQ(schedule.decide(13 * H, 30.0f, isOn), DecisionResult::POWER_OFF);
        EXPECT_EQ(schedule.decide(13 * H, 29.9f, isOn), unchanged);
        EXPECT_EQ(schedule.decide(13 * H, 28.0f, isOn), unchanged);
        EXPECT_EQ(schedule.decide(13 * H, 27.9f, isOn), DecisionResult::POWER_ON);
    }
}

TEST_F(DailyScheduleTest, OnDemandFan)
{
    DailySchedule schedule(3, 0);
    fillDay(schedule, true);
    for (bool isOn : {false, true})
    {
        const DecisionResult unchanged = isOn ? DecisionResult::POWER_ON : DecisionResult::POWER_OFF;
        EXPECT_EQ(schedule.decide(13 * H, 30.0f, isOn), DecisionResult::POWER_ON);
        EXPECT_EQ(schedule.decide(13 * H, 29.9f, isOn), unchanged);
        EXPECT_EQ(schedule.decide(13 * H, 28.0f, isOn), unchanged);
        EXPECT_EQ(schedule.decide(13 * H, 27.9f, isOn), DecisionResult::POWER_OFF);
    }
}

TEST_F(DailyScheduleTest, SettersStoreValidAndRejectInvalidValues)
{
    DailySchedule schedule(3, 0);
    EXPECT_TRUE(schedule.setActiveAbove(true));
    EXPECT_TRUE(schedule.getActiveAbove());

    EXPECT_TRUE(schedule.setHysteresis(1.5f));
    EXPECT_FALSE(schedule.setHysteresis(0));
    EXPECT_FALSE(schedule.setHysteresis(-1));
    EXPECT_FALSE(schedule.setHysteresis(NAN));
    EXPECT_FALSE(schedule.setHysteresis(INFINITY));
    EXPECT_FLOAT_EQ(schedule.getHysteresis(), 1.5f); // rejected values change nothing
}

TEST_F(DailyScheduleTest, SurvivesRestart)
{
    {
        DailySchedule schedule(3, 0);
        fillDay(schedule, true);
    }
    DailySchedule restarted(3, 0);
    ASSERT_TRUE(restarted.load());
    EXPECT_FLOAT_EQ(restarted.getHysteresis(), 2);
    EXPECT_TRUE(restarted.getActiveAbove());
    EXPECT_EQ(restarted.decide(9 * H, std::nullopt, false), DecisionResult::POWER_ON);
    EXPECT_EQ(restarted.decide(13 * H, 27.9f, true), DecisionResult::POWER_OFF);

    DailySchedule other(3, 1); // another relay of the same device
    EXPECT_TRUE(other.load());
    EXPECT_EQ(other.decide(9 * H, std::nullopt, false), DecisionResult::NO_ENTRY);
}

TEST_F(DailyScheduleTest, LongestScheduleSurvivesRestart)
{
    EntryList entries;
    for (uint32_t i = 0; i < SCHEDULE_ENTRY_MAX; i++)
    {
        ScheduleEntry entry;
        entry.startSeconds = SECONDS_PER_DAY - 1 - i;
        entry.threshold = -1.23457e+06f;
        entry.behavior = ScheduleEntry::Behavior::ON_DEMAND;
        ASSERT_TRUE(entries.put(entry));
    }
    DailySchedule schedule(255, 255); // longest namespace
    ASSERT_TRUE(schedule.setHysteresis(1));
    ASSERT_TRUE(schedule.setNewSchedule(entries));
    DailySchedule restarted(255, 255);
    ASSERT_TRUE(restarted.load());
    EXPECT_EQ(restarted.decide(12 * H, 0.0f, true), DecisionResult::POWER_OFF);
}

TEST_F(DailyScheduleTest, FailedWriteChangesNothing)
{
    DailySchedule schedule(3, 0);
    fillDay(schedule, false);
    EntryList entries;
    ASSERT_TRUE(entries.fromCsv("v1\n0,O,0\n"));

    FakeNvs::failWrites = true;
    EXPECT_FALSE(schedule.setNewSchedule(entries));
    EXPECT_FALSE(schedule.setHysteresis(5));
    EXPECT_FALSE(schedule.setActiveAbove(true));
    EXPECT_FALSE(schedule.clear());

    EXPECT_EQ(schedule.decide(9 * H, std::nullopt, false), DecisionResult::POWER_ON);
    EXPECT_FLOAT_EQ(schedule.getHysteresis(), 2);
    EXPECT_FALSE(schedule.getActiveAbove());
}

TEST_F(DailyScheduleTest, DamagedEntriesLeaveListEmptyAndNvsUntouched)
{
    {
        NvsStorage::Session session("sched_3_0", false);
        ASSERT_TRUE(NvsStorage::writeString("entries", "v1\n28800,I,0\n43200,X,30\n"));
    }
    DailySchedule schedule(3, 0);
    EXPECT_FALSE(schedule.load());
    EXPECT_EQ(schedule.decide(9 * H, std::nullopt, true), DecisionResult::NO_ENTRY);
    EXPECT_EQ(FakeNvs::store["sched_3_0"]["entries"].text, "v1\n28800,I,0\n43200,X,30\n");
}

TEST_F(DailyScheduleTest, ClearDeletesStoredValues)
{
    DailySchedule schedule(3, 0);
    fillDay(schedule, true);
    ASSERT_TRUE(schedule.clear());
    EXPECT_EQ(schedule.decide(9 * H, std::nullopt, true), DecisionResult::NO_ENTRY);
    EXPECT_FLOAT_EQ(schedule.getHysteresis(), 0);
    EXPECT_FALSE(schedule.getActiveAbove());
    EXPECT_TRUE(FakeNvs::store["sched_3_0"].empty());
}

TEST_F(DailyScheduleTest, InvalidStoredHysteresisCountsAsNotSet)
{
    {
        NvsStorage::Session session("sched_3_0", false);
        ASSERT_TRUE(NvsStorage::writeFloat("hysteresis", -1));
    }
    DailySchedule schedule(3, 0);
    EXPECT_TRUE(schedule.load());
    EXPECT_FLOAT_EQ(schedule.getHysteresis(), 0);
}

TEST_F(DailyScheduleTest, OnDemandWithoutHysteresisDecidesNothing)
{
    EntryList entries;
    ASSERT_TRUE(entries.fromCsv("v1\n28800,I,0\n43200,D,30\n"));
    DailySchedule schedule(3, 0);
    ASSERT_TRUE(schedule.setNewSchedule(entries));
    EXPECT_EQ(schedule.decide(13 * H, 20.0f, true), DecisionResult::NO_HYSTERESIS);
    EXPECT_EQ(schedule.decide(13 * H, 40.0f, true), DecisionResult::NO_HYSTERESIS);
    EXPECT_EQ(schedule.decide(9 * H, std::nullopt, false), DecisionResult::POWER_ON); // fixed entries still work
}


TEST_F(DailyScheduleTest, KnowsItsRelay)
{
    DailySchedule schedule(3, 1);
    EXPECT_EQ(schedule.getRelayDeviceId(), 3);
    EXPECT_EQ(schedule.getRelayEntityIdx(), 1);
}

TEST_F(DailyScheduleTest, NameAndMeasurementSurviveRestartUntilCleared)
{
    using Source = MeasurementRef::Source;
    MeasurementRef remote;
    remote.source = Source::REMOTE;
    remote.remoteDeviceId = 5;
    remote.remoteEntityIdx = 1;
    {
        DailySchedule schedule(3, 0);
        EXPECT_STREQ(schedule.getName(), "");
        EXPECT_EQ(schedule.getMeasurement().source, Source::NONE);
        ASSERT_TRUE(schedule.setName("Winterbetrieb"));
        ASSERT_TRUE(schedule.setMeasurement(remote));
    }
    DailySchedule restarted(3, 0);
    ASSERT_TRUE(restarted.load()); // no entries stored, the rest is loaded anyway
    EXPECT_STREQ(restarted.getName(), "Winterbetrieb");
    EXPECT_EQ(restarted.getMeasurement().source, Source::REMOTE);
    EXPECT_EQ(restarted.getMeasurement().remoteDeviceId, 5);
    EXPECT_EQ(restarted.getMeasurement().remoteEntityIdx, 1);

    ASSERT_TRUE(restarted.clear());
    EXPECT_STREQ(restarted.getName(), "");
    EXPECT_EQ(restarted.getMeasurement().source, Source::NONE);
}

TEST_F(DailyScheduleTest, RejectedNameOrFailedWriteChangesNothing)
{
    using Source = MeasurementRef::Source;
    MeasurementRef local;
    local.source = Source::LOCAL;
    local.localSensorId = 2;
    DailySchedule schedule(3, 0);
    ASSERT_TRUE(schedule.setName("Winterbetrieb"));
    ASSERT_TRUE(schedule.setMeasurement(local));
    EXPECT_FALSE(schedule.setName(nullptr));
    EXPECT_FALSE(schedule.setName("12345678901234567890123456789012")); // 32 characters
    FakeNvs::failWrites = true;
    EXPECT_FALSE(schedule.setName("Summer"));
    EXPECT_FALSE(schedule.setMeasurement(MeasurementRef()));
    EXPECT_STREQ(schedule.getName(), "Winterbetrieb");
    EXPECT_EQ(schedule.getMeasurement().source, Source::LOCAL);
    EXPECT_EQ(schedule.getMeasurement().localSensorId, 2);
}
