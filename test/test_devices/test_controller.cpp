// I: capability query (EntityBase::as<T>(), replaces dynamic_cast - the ESP32 builds with
// -fno-rtti) and the controller core: per tick it turns each relay's mode into desiredOn +
// lastDecision, in AUTO by the DailySchedule of the relay.
#include <climits>
#include "TestSupport.h"
#include "devices/ApDeviceRegistry.h"
#include "control/Controller.h"
#include "control/DailySchedule.h"
#include "FakeSensorManager.h"

namespace
{
    constexpr unsigned long T = 1000000;
    constexpr uint32_t H = 3600;
    constexpr uint32_t NOON = 12 * H;

    // ---------- capability query ----------

    class Capabilities : public DeviceTest
    {
    };

    // ---------- controller ----------

    // The registry keeps its devices in a file-scope array that survives from test to test:
    // SetUp() starts from an empty NVS, TearDown() removes every device again.
    class ControllerTest : public DeviceTest
    {
    protected:
        void SetUp() override
        {
            DeviceTest::SetUp();
            ApDeviceRegistry::init();
        }
        void TearDown() override
        {
            {
                ApDeviceRegistry::Lock lock;
                for (uint8_t i = 0; i < DEVICE_MAX; i++)
                    ApDeviceRegistry::remove(i);
            }
            DeviceTest::TearDown();
        }
        static void createPlug(const char *mac)
        {
            ApDeviceRegistry::Lock lock; // create() requires a held lock
            JsonDoc doc;
            ASSERT_TRUE(ApDeviceRegistry::create(plugS(doc, mac)));
        }
        // runs <check> on the relay at entity position 0 of device <id>, under a lock that is
        // released again before the next Controller::update() takes its own
        template <typename Check>
        static void withRelay(uint8_t id, Check check)
        {
            ApDeviceRegistry::Lock lock;
            ApDevice *device = ApDeviceRegistry::find(lock, id);
            ASSERT_NE(device, nullptr);
            ApDeviceRelayBase *relay = device->getEntity(0)->as<ApDeviceRelayBase>();
            ASSERT_NE(relay, nullptr);
            check(*relay);
        }
    };
}

TEST_F(Capabilities, RelayAnswersWithItsOwnAddress)
{
    DevicePtr plug = onboardPlugS();
    ASSERT_NE(plug, nullptr);
    EntityBase *entity = plug->getEntity(0);
    ASSERT_NE(entity, nullptr);
    // same address as a direct cast - getCapability() must hand out the relay part, never a
    // differently offset "this" (matters as soon as a class inherits a second interface)
    EXPECT_EQ(entity->as<ApDeviceRelayBase>(), static_cast<ApDeviceRelayBase *>(entity));
    EXPECT_EQ(entity->as<ApDeviceRelayBase>(), relayAt(*plug, 0));
}

TEST_F(Capabilities, MeasurementEntitiesAreNoRelays)
{
    DevicePtr plug = onboardPlugS();
    ASSERT_NE(plug, nullptr);
    for (uint8_t idx = 1; idx < plug->getEntityCount(); idx++)
    {
        ASSERT_NE(plug->getEntity(idx), nullptr);
        EXPECT_EQ(plug->getEntity(idx)->as<ApDeviceRelayBase>(), nullptr) << "position " << int(idx);
    }
}

TEST_F(ControllerTest, ForcedOnWantsOnAndDecides)
{
    createPlug(TEST_MAC);
    withRelay(0, [](ApDeviceRelayBase &relay) { ASSERT_TRUE(relay.setMode(RelayMode::FORCED_ON)); });
    Controller::update(T, NOON);
    withRelay(0, [](ApDeviceRelayBase &relay) {
        EXPECT_TRUE(relay.getDesiredOn());
        EXPECT_EQ(relay.getLastDecision(), T);
    });
}

TEST_F(ControllerTest, ForcedOffWantsOffAndDecides)
{
    createPlug(TEST_MAC);
    withRelay(0, [](ApDeviceRelayBase &relay) {
        relay.setDesiredOn(true);
        ASSERT_TRUE(relay.setMode(RelayMode::FORCED_OFF));
    });
    Controller::update(T, NOON);
    withRelay(0, [](ApDeviceRelayBase &relay) {
        EXPECT_FALSE(relay.getDesiredOn());
        EXPECT_EQ(relay.getLastDecision(), T);
    });
}

TEST_F(ControllerTest, DecisionIsRenewedEveryTick) // keeps the failsafe renewal going
{
    createPlug(TEST_MAC);
    withRelay(0, [](ApDeviceRelayBase &relay) { ASSERT_TRUE(relay.setMode(RelayMode::FORCED_ON)); });
    Controller::update(T, NOON);
    Controller::update(T + 1000, NOON);
    withRelay(0, [](ApDeviceRelayBase &relay) { EXPECT_EQ(relay.getLastDecision(), T + 1000); });
}

TEST_F(ControllerTest, ModeChangeTakesEffectInTheNextTick)
{
    createPlug(TEST_MAC);
    withRelay(0, [](ApDeviceRelayBase &relay) { ASSERT_TRUE(relay.setMode(RelayMode::FORCED_ON)); });
    Controller::update(T, NOON);
    withRelay(0, [](ApDeviceRelayBase &relay) { ASSERT_TRUE(relay.setMode(RelayMode::FORCED_OFF)); });
    Controller::update(T + 1000, NOON);
    withRelay(0, [](ApDeviceRelayBase &relay) { EXPECT_FALSE(relay.getDesiredOn()); });
}

// AUTO without a rule: no decision -> lastDecision stays 0 -> the relay never gets a request
// (reboot rule) and a running one drops via toggle_after
TEST_F(ControllerTest, AutoWithoutRuleDecidesNothing)
{
    createPlug(TEST_MAC);
    withRelay(0, [](ApDeviceRelayBase &relay) {
        ASSERT_EQ(relay.getMode(), RelayMode::AUTO);
        relay.setDesiredOn(true);
    });
    Controller::update(T, NOON);
    withRelay(0, [](ApDeviceRelayBase &relay) {
        EXPECT_TRUE(relay.getDesiredOn()) << "untouched";
        EXPECT_EQ(relay.getLastDecision(), 0u);
    });
}

TEST_F(ControllerTest, AutoStopsDecidingAfterForcedOn) // the 170 s step of the hardware test sequence
{
    createPlug(TEST_MAC);
    withRelay(0, [](ApDeviceRelayBase &relay) { ASSERT_TRUE(relay.setMode(RelayMode::FORCED_ON)); });
    Controller::update(T, NOON);
    withRelay(0, [](ApDeviceRelayBase &relay) { ASSERT_TRUE(relay.setMode(RelayMode::AUTO)); });
    Controller::update(T + 1000, NOON);
    withRelay(0, [](ApDeviceRelayBase &relay) {
        EXPECT_EQ(relay.getLastDecision(), T) << "decision ages, failsafe is no longer renewed";
    });
}

// A mode this firmware does not know (e.g. after a rollback) is never acted upon
TEST_F(ControllerTest, UnknownModeDecidesNothing)
{
    createPlug(TEST_MAC);
    FakeNvs::setInt(NS0, "e0_mode", 99);
    // load device 0 again from the NVS; the old object is not freed - acceptable in a test,
    // remove() would erase the NVS that is needed here
    ApDeviceRegistry::init();
    withRelay(0, [](ApDeviceRelayBase &relay) { ASSERT_EQ(relay.getMode(), RelayMode::NOT_IN_LIST); });
    Controller::update(T, NOON);
    withRelay(0, [](ApDeviceRelayBase &relay) { EXPECT_EQ(relay.getLastDecision(), 0u); });
}

TEST_F(ControllerTest, EachDeviceFollowsItsOwnMode)
{
    createPlug("8cbfeaa03301");
    createPlug("8cbfeaa03302");
    withRelay(0, [](ApDeviceRelayBase &relay) { ASSERT_TRUE(relay.setMode(RelayMode::FORCED_ON)); });
    Controller::update(T, NOON);
    withRelay(0, [](ApDeviceRelayBase &relay) { EXPECT_EQ(relay.getLastDecision(), T); });
    withRelay(1, [](ApDeviceRelayBase &relay) { EXPECT_EQ(relay.getLastDecision(), 0u); });
}

TEST_F(ControllerTest, NoDevicesNoProblem)
{
    Controller::update(T, NOON); // empty registry: nothing to do, no crash, lock released again
    ApDeviceRegistry::Lock lock;
    EXPECT_EQ(ApDeviceRegistry::getFreeSlots(), DEVICE_MAX);
}

// ---------- schedules ----------
// The controller keeps its schedules in a file-scope list that survives from test to test:
// one init() for the whole suite, and the suite stays the last one in this file.
namespace
{
    constexpr uint8_t FIXED = 0;      // 08:00 on, 20:00 off
    constexpr uint8_t LOCAL = 1;      // heating by local sensor 3: on below 28, off from 30
    constexpr uint8_t TWO_RELAYS = 2; // position 0 always off, position 1 always on
    constexpr uint8_t REMOTE = 3;     // on from 10 W measured at device FIXED, off below 8
    constexpr uint8_t EMPTY = 4;      // nothing stored
    constexpr uint8_t DEVICES = 5;
    constexpr uint8_t SENSOR = 3;

    class ControllerSchedules : public ::testing::Test
    {
    protected:
        static void store(uint8_t deviceId, uint8_t entityIdx, const char *csv, const MeasurementRef &ref = {}, bool activeAbove = false)
        {
            DailySchedule schedule(deviceId, entityIdx);
            EntryList entries;
            ASSERT_TRUE(entries.fromCsv(csv));
            ASSERT_TRUE(schedule.setNewSchedule(entries));
            ASSERT_TRUE(schedule.setHysteresis(2));
            ASSERT_TRUE(schedule.setActiveAbove(activeAbove));
            ASSERT_TRUE(schedule.setMeasurement(ref));
        }
        static void SetUpTestSuite()
        {
            FakeNvs::reset();
            FakeArduino::reset();
            NvsStorage::init();
            ApDeviceRegistry::init();
            {
                ApDeviceRegistry::Lock lock;
                for (uint8_t id = 0; id < DEVICES; id++)
                {
                    const std::string mac = "8cbfeaa0330" + std::to_string(id);
                    JsonDoc doc;
                    JsonObject data = id != TWO_RELAYS ? plugS(doc, mac.c_str())
                                                       : addCredentials(parse(doc, R"({"type":"Shelly Gen2/3","entities":[
                        {"type":"Shelly Gen3 Plug S","name":"A","output":0},
                        {"type":"Shelly Gen3 Plug S","name":"B","output":1}]})"), mac.c_str());
                    ASSERT_TRUE(ApDeviceRegistry::create(data));
                }
            }
            store(FIXED, 0, "v1\n28800,I,0\n72000,O,0\n");
            MeasurementRef local;
            local.source = MeasurementRef::Source::LOCAL;
            local.localSensorId = SENSOR;
            store(LOCAL, 0, "v1\n0,D,30\n", local);
            store(TWO_RELAYS, 0, "v1\n0,O,0\n");
            store(TWO_RELAYS, 1, "v1\n0,I,0\n");
            MeasurementRef remote;
            remote.source = MeasurementRef::Source::REMOTE;
            remote.remoteDeviceId = FIXED;
            remote.remoteEntityIdx = 1; // power
            store(REMOTE, 0, "v1\n0,D,10\n", remote, true);
            Controller::init(); // loads everything back from the NVS, as after a reboot
        }
        static void TearDownTestSuite()
        {
            ApDeviceRegistry::Lock lock;
            for (uint8_t id = 0; id < DEVICE_MAX; id++)
                Controller::removeDevice(lock, id);
        }
        void SetUp() override
        {
            FakeRtos::violations = 0;
            FakeSensors::values.clear();
            ApDeviceRegistry::Lock lock;
            for (uint8_t id = 0; id < DEVICES; id++)
            {
                ApDevice *device = ApDeviceRegistry::find(lock, id);
                ASSERT_NE(device, nullptr);
                device->setOnline(false, T);
                for (uint8_t idx = 0; idx < (id == TWO_RELAYS ? 2 : 1); idx++)
                {
                    relayAt(*device, idx)->setDesiredOn(false);
                    relayAt(*device, idx)->setLastDecision(0);
                    ASSERT_TRUE(relayAt(*device, idx)->setMode(RelayMode::AUTO));
                }
            }
        }
        void TearDown() override { EXPECT_EQ(FakeRtos::violations, 0) << "a mutex was taken twice"; }

        static bool wantsOn(uint8_t id, uint8_t idx = 0)
        {
            ApDeviceRegistry::Lock lock;
            return relayAt(*ApDeviceRegistry::find(lock, id), idx)->getDesiredOn();
        }
        static unsigned long decidedAt(uint8_t id, uint8_t idx = 0)
        {
            ApDeviceRegistry::Lock lock;
            return relayAt(*ApDeviceRegistry::find(lock, id), idx)->getLastDecision();
        }
    };
}

TEST_F(ControllerSchedules, FixedTimesNeedNoMeasurement)
{
    Controller::update(T, 9 * H);
    EXPECT_TRUE(wantsOn(FIXED));
    EXPECT_EQ(decidedAt(FIXED), T);
    Controller::update(T + 1000, 21 * H);
    EXPECT_FALSE(wantsOn(FIXED));
    EXPECT_EQ(decidedAt(FIXED), T + 1000) << "off is a decision, too";
}

TEST_F(ControllerSchedules, EveryRelayFollowsItsOwnSchedule) // device and position both count
{
    Controller::update(T, 9 * H);
    EXPECT_TRUE(wantsOn(FIXED));
    EXPECT_FALSE(wantsOn(TWO_RELAYS, 0));
    EXPECT_TRUE(wantsOn(TWO_RELAYS, 1));
    EXPECT_EQ(decidedAt(TWO_RELAYS, 0), T);
}

TEST_F(ControllerSchedules, LocalSensorWithHysteresis)
{
    FakeSensors::values[SENSOR] = 27.0f;
    Controller::update(T, NOON);
    EXPECT_TRUE(wantsOn(LOCAL));
    FakeSensors::values[SENSOR] = 29.0f; // between the switching points: stays on
    Controller::update(T + 1000, NOON);
    EXPECT_TRUE(wantsOn(LOCAL));
    EXPECT_EQ(decidedAt(LOCAL), T + 1000);
    FakeSensors::values[SENSOR] = 30.0f;
    Controller::update(T + 2000, NOON);
    EXPECT_FALSE(wantsOn(LOCAL));
}

TEST_F(ControllerSchedules, FailedSensorLetsTheDecisionAge)
{
    FakeSensors::values[SENSOR] = 27.0f;
    Controller::update(T, NOON);
    FakeSensors::values.clear();
    Controller::update(T + 1000, NOON);
    EXPECT_TRUE(wantsOn(LOCAL)) << "untouched";
    EXPECT_EQ(decidedAt(LOCAL), T) << "failsafe is no longer renewed";
    EXPECT_EQ(decidedAt(FIXED), T + 1000) << "other relays go on";
}

TEST_F(ControllerSchedules, RemoteMeasurementCountsOnlyWhileOnline)
{
    Controller::update(T, NOON);
    EXPECT_EQ(decidedAt(REMOTE), 0u);
    {
        ApDeviceRegistry::Lock lock;
        JsonDoc doc;
        ApDeviceRegistry::find(lock, FIXED)->applyResponse(parse(doc, PLUG_S_GEN3_STATUS), T); // 12.5 W
    }
    Controller::update(T + 1000, NOON);
    EXPECT_TRUE(wantsOn(REMOTE));
    EXPECT_EQ(decidedAt(REMOTE), T + 1000);
}

TEST_F(ControllerSchedules, EmptyScheduleDecidesNothingButManualWorks)
{
    Controller::update(T, NOON);
    EXPECT_EQ(decidedAt(EMPTY), 0u);
    {
        ApDeviceRegistry::Lock lock;
        ASSERT_TRUE(relayAt(*ApDeviceRegistry::find(lock, EMPTY), 0)->setMode(RelayMode::FORCED_ON));
    }
    Controller::update(T + 1000, NOON);
    EXPECT_TRUE(wantsOn(EMPTY));
}

TEST_F(ControllerSchedules, InvalidClockStopsOnlyAuto)
{
    {
        ApDeviceRegistry::Lock lock;
        ASSERT_TRUE(relayAt(*ApDeviceRegistry::find(lock, EMPTY), 0)->setMode(RelayMode::FORCED_ON));
    }
    Controller::update(T, std::nullopt);
    EXPECT_EQ(decidedAt(FIXED), 0u);
    EXPECT_TRUE(wantsOn(EMPTY));
    EXPECT_EQ(decidedAt(EMPTY), T);
}

// ---------- minimum times ----------
// The heating relay LOCAL together with a simulated plug: second by second the plug's own
// toggle_after, the controller and the worker (same order as NetworkWorker::processDevice()).
// The worker runs several times per controller tick, as on the ESP32: it may see a change of
// the plug and act on it before the controller decides again.
namespace
{
    class ControllerMinTimes : public ControllerSchedules
    {
    protected:
        void SetUp() override
        {
            ApDeviceRegistry::init(); // fresh relays as after a reboot (old objects are not freed, test only)
            ControllerSchedules::SetUp();
            minTimes(0, 60, 300);
        }
        static void minTimes(int minOn, int minOff, int failsafe)
        {
            ApDeviceRegistry::Lock lock;
            ApDeviceRelayBase *relay = relayAt(*ApDeviceRegistry::find(lock, LOCAL), 0);
            ASSERT_TRUE(relay->setMinOnSeconds(minOn) && relay->setMinOffSeconds(minOff) && relay->setFailsafeSeconds(failsafe));
        }
        static void mode(RelayMode m)
        {
            ApDeviceRegistry::Lock lock;
            ASSERT_TRUE(relayAt(*ApDeviceRegistry::find(lock, LOCAL), 0)->setMode(m));
        }
        void reboot() { ApDeviceRegistry::init(); }
        static void cold() { FakeSensors::values[SENSOR] = 20.0f; }
        static void hot() { FakeSensors::values[SENSOR] = 35.0f; }

        // runs <seconds>, returns after how many seconds the plug switched first (-1: not at all)
        int run(int seconds)
        {
            int first = -1;
            for (int s = 1; s <= seconds; s++)
            {
                now += 1000;
                FakeArduino::now = now; // markSwitchState() asks millis() itself
                const bool before = plugOn;
                if (plugOn && now - plugTimer >= toggleAfter * 1000UL)
                    plugOn = false;
                Controller::update(now, NOON);
                for (int cycle = 0; cycle < WORKER_CYCLES_PER_TICK; cycle++)
                    worker();
                if (plugOn != before && first < 0)
                    first = s;
            }
            return first;
        }
        void worker()
        {
            ApDeviceRegistry::Lock lock;
            ApDevice *device = ApDeviceRegistry::find(lock, LOCAL);
            ApDeviceRequest requests[2];
            const uint8_t count = device->getDueRequests(now, requests, 2);
            if (count == 0 && !device->isStatusDue(now))
                return;
            device->setLastTry(now);
            attempts++;
            if (!reachable)
            {
                device->setOnline(false, now);
                return;
            }
            if (count > 0)
            {
                const std::string uri = requests[0].uri;
                plugOn = uri.find("on=true") != std::string::npos;
                plugTimer = now;
                if (plugOn)
                    toggleAfter = std::stoul(uri.substr(uri.find("toggle_after=") + 13));
            }
            JsonDoc doc;
            device->applyResponse(parse(doc, plugOn ? R"({"switch:0":{"output":true}})" : R"({"switch:0":{"output":false}})"), now);
            if (count > 0)
                device->confirmRequest(requests[0], now);
        }
        static constexpr int WORKER_CYCLES_PER_TICK = 3;
        unsigned long now = T;
        bool plugOn = false;
        bool reachable = true;
        int attempts = 0;
        unsigned long plugTimer = 0;
        unsigned long toggleAfter = 0;
    };
}

TEST_F(ControllerMinTimes, PauseIsKeptBeforeSwitchingOnAgain)
{
    cold();
    EXPECT_EQ(run(30), 1) << "status and switching on within the same tick, no waiting";
    hot();
    EXPECT_LE(run(1), 1);
    EXPECT_FALSE(plugOn);
    cold();
    EXPECT_NEAR(run(120), 60, 1);
    EXPECT_TRUE(plugOn);
}

TEST_F(ControllerMinTimes, MinimumOnTimeOutlastsTheFailsafe)
{
    minTimes(120, 0, 30);
    cold();
    run(2);
    ASSERT_TRUE(plugOn);
    hot();
    EXPECT_NEAR(run(200), 120, 1) << "renewed while waiting, then off";
    EXPECT_FALSE(plugOn);
}

TEST_F(ControllerMinTimes, DropByFailsafeStartsThePause)
{
    minTimes(0, 60, 30);
    cold();
    run(5);
    ASSERT_TRUE(plugOn);
    FakeSensors::values.clear(); // sensor fails: no renewal, the plug drops by itself
    ASSERT_GT(run(60), 0);
    ASSERT_FALSE(plugOn);
    int off = 0;
    cold(); // sensor is back
    while (!plugOn && off < 200)
    {
        run(1);
        off++;
    }
    EXPECT_GT(off, 10) << "pause counts from the drop";
    EXPECT_LT(off, 61);
}

TEST_F(ControllerMinTimes, ManualSwitchingNeverWaits)
{
    minTimes(600, 600, 300);
    mode(RelayMode::FORCED_ON);
    EXPECT_EQ(run(5), 1);
    run(10);
    mode(RelayMode::FORCED_OFF);
    EXPECT_EQ(run(5), 1);
    run(10);
    mode(RelayMode::FORCED_ON);
    EXPECT_EQ(run(5), 1);
}

TEST_F(ControllerMinTimes, RebootWithRunningRelayKeepsItOn)
{
    minTimes(0, 600, 300);
    cold();
    run(20);
    ASSERT_TRUE(plugOn);
    reboot();
    EXPECT_EQ(run(400), -1) << "no gap";
    EXPECT_TRUE(plugOn);
}

TEST_F(ControllerMinTimes, RebootWithRelayOffDoesNotWait)
{
    minTimes(0, 600, 300);
    cold();
    run(20);
    hot();
    run(20);
    ASSERT_FALSE(plugOn);
    reboot();
    cold();
    EXPECT_EQ(run(20), 1);
}

TEST_F(ControllerMinTimes, OfflineDeviceComesBack)
{
    minTimes(0, 60, 30);
    cold();
    run(20);
    ASSERT_TRUE(plugOn);
    reachable = false;
    run(120);
    EXPECT_FALSE(plugOn) << "dropped by its own timer";
    reachable = true;
    const int on = run(200);
    EXPECT_GT(on, 0);
    EXPECT_TRUE(plugOn);
}

TEST_F(ControllerMinTimes, PauseSurvivesTheMillisOverflow)
{
    now = ULONG_MAX - 70000;
    cold();
    run(5);
    hot();
    run(30);
    ASSERT_FALSE(plugOn);
    cold();
    EXPECT_NEAR(run(120), 31, 2);
}

TEST_F(ControllerMinTimes, OfflineDeviceIsTriedOnlyEveryRetryInterval)
{
    minTimes(0, 60, 30);
    cold();
    run(20);
    reachable = false;
    attempts = 0;
    run(120);
    EXPECT_LE(attempts, 6);
}

TEST_F(ControllerMinTimes, DropWhileOfflineStartsThePause)
{
    minTimes(0, 600, 30);
    cold();
    run(20);
    reachable = false;
    run(60);
    ASSERT_FALSE(plugOn);
    reachable = true;
    EXPECT_GT(run(700), 500) << "switched on again without the pause";
}

namespace
{
    int countLog(const char *text)
    {
        int n = 0;
        for (size_t pos = FakeArduino::serialOutput.find(text); pos != std::string::npos; pos = FakeArduino::serialOutput.find(text, pos + 1))
            n++;
        return n;
    }
}

TEST_F(ControllerMinTimes, LogsDecisionAndEffectOnlyOnChange)
{
    minTimes(0, 60, 30);
    FakeArduino::serialOutput.clear();
    cold();
    run(100); // several renewals
    EXPECT_EQ(countLog("apDev_1 Relay 1: switch on (AUTO, value 20.0)"), 1);
    EXPECT_EQ(countLog("apDev_1 Relay 1: relay is on"), 1);
    hot();
    run(20);
    EXPECT_EQ(countLog("apDev_1 Relay 1: switch off (AUTO, value 35.0)"), 1);
    EXPECT_EQ(countLog("apDev_1 Relay 1: relay is off"), 1);
    mode(RelayMode::FORCED_ON);
    run(5);
    EXPECT_EQ(countLog("switch on (FORCED_ON)"), 1);
}

TEST_F(ControllerMinTimes, LogShowsADropByFailsafe) // effect without a decision
{
    minTimes(0, 60, 30);
    cold();
    run(5);
    FakeArduino::serialOutput.clear();
    FakeSensors::values.clear();
    run(60);
    EXPECT_EQ(countLog("apDev_1 Relay 1: relay is off"), 1);
    EXPECT_EQ(countLog("apDev_1 Relay 1: switch"), 0);
}

// Sensor back during the pause after a drop: it is cold, but the relay has to stay off for now
TEST_F(ControllerMinTimes, LogNamesTheRunningMinimumTime)
{
    minTimes(0, 60, 30);
    cold();
    run(5);
    FakeSensors::values.clear();
    for (int i = 0; i < 60 && plugOn; i++)
        run(1);
    ASSERT_FALSE(plugOn);
    run(2);
    FakeArduino::serialOutput.clear();
    cold();
    run(20);
    EXPECT_EQ(countLog("apDev_1 Relay 1: minimum time running, stays off (AUTO, value 20.0)"), 1);
    EXPECT_EQ(countLog("apDev_1 Relay 1: switch"), 0);
    run(60);
    EXPECT_EQ(countLog("apDev_1 Relay 1: switch on (AUTO, value 20.0)"), 1);
    EXPECT_EQ(countLog("minimum time running"), 1);
}

// Off must not wait for the retry pause of the last renewal
TEST_F(ControllerMinTimes, NewDecisionGoesOutAtOnce)
{
    int worst = 0;
    minTimes(0, 0, 30);
    for (int offset = 0; offset < 15; offset++) // every position within the renewal interval
    {
        cold();
        run(40 + offset);
        ASSERT_TRUE(plugOn);
        hot();
        worst = std::max(worst, run(30));
        ASSERT_FALSE(plugOn);
        run(20);
    }
    EXPECT_LE(worst, 2);
}
TEST_F(ControllerMinTimes, ManualChangeRightAfterSwitchingGoesOutAtOnce)
{
    mode(RelayMode::FORCED_ON);
    run(3);
    ASSERT_TRUE(plugOn);
    mode(RelayMode::FORCED_OFF);
    EXPECT_LE(run(30), 2);
}

// ---------- remove a device ----------
// every test starts with all devices and schedules again
namespace
{
    class ControllerRemove : public ControllerSchedules
    {
    protected:
        static void SetUpTestSuite() {}
        static void TearDownTestSuite() {}
        void SetUp() override
        {
            ControllerSchedules::SetUpTestSuite();
            ControllerSchedules::SetUp();
        }
        void TearDown() override
        {
            FakeNvs::failWrites = false;
            ControllerSchedules::TearDown();
            ControllerSchedules::TearDownTestSuite();
        }
        static bool remove(uint8_t id)
        {
            ApDeviceRegistry::Lock lock;
            return Controller::removeDevice(lock, id);
        }
        static bool exists(uint8_t id)
        {
            ApDeviceRegistry::Lock lock;
            return ApDeviceRegistry::find(lock, id) != nullptr;
        }
        static bool hasSchedule(uint8_t deviceId, uint8_t entityIdx)
        {
            char ns[NvsStorage::NVS_KEY_LEN] = {};
            snprintf(ns, sizeof(ns), "sched_%u_%u", deviceId, entityIdx);
            return FakeNvs::keyCount(ns) > 0;
        }
    };
}

TEST_F(ControllerRemove, TakesAllSchedulesOfTheDevice)
{
    ASSERT_TRUE(hasSchedule(TWO_RELAYS, 0) && hasSchedule(TWO_RELAYS, 1));
    ASSERT_TRUE(remove(TWO_RELAYS));
    EXPECT_FALSE(exists(TWO_RELAYS));
    EXPECT_FALSE(hasSchedule(TWO_RELAYS, 0));
    EXPECT_FALSE(hasSchedule(TWO_RELAYS, 1));
    Controller::update(T, 9 * H);
    EXPECT_TRUE(wantsOn(FIXED)) << "the others go on";
    EXPECT_TRUE(hasSchedule(LOCAL, 0) && hasSchedule(REMOTE, 0));
}

TEST_F(ControllerRemove, ReaderOfItsMeasurementStaysWithoutMeasurement)
{
    ASSERT_TRUE(remove(FIXED)); // REMOTE reads its power
    EXPECT_TRUE(exists(REMOTE));
    DailySchedule stored(REMOTE, 0);
    ASSERT_TRUE(stored.load());
    EXPECT_EQ(stored.getMeasurement().source, MeasurementRef::Source::NONE);
    EXPECT_FLOAT_EQ(stored.getHysteresis(), 2) << "the rest is kept";
    DailySchedule local(LOCAL, 0);
    ASSERT_TRUE(local.load());
    EXPECT_EQ(local.getMeasurement().source, MeasurementRef::Source::LOCAL) << "not affected";
    Controller::update(T, NOON);
    EXPECT_EQ(decidedAt(REMOTE), 0u);
}

TEST_F(ControllerRemove, FailedWriteKeepsTheDevice)
{
    FakeNvs::failWrites = true;
    EXPECT_FALSE(remove(TWO_RELAYS));
    FakeNvs::failWrites = false;
    EXPECT_TRUE(exists(TWO_RELAYS));
    Controller::update(T, 9 * H);
    EXPECT_TRUE(wantsOn(TWO_RELAYS, 1)) << "still works";
    EXPECT_TRUE(remove(TWO_RELAYS)) << "second try";
}
