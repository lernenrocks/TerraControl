// I: capability query (EntityBase::as<T>(), replaces dynamic_cast - the ESP32 builds with
// -fno-rtti) and the controller core: per tick it turns each relay's mode into desiredOn +
// lastDecision. Rules (AUTO) follow later.
#include "TestSupport.h"
#include "devices/ApDeviceRegistry.h"
#include "control/Controller.h"

namespace
{
    constexpr unsigned long T = 1000000;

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
            Controller::setPocTemperature(0.0f, false); // proof of concept off unless a test sets it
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
    Controller::update(T);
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
    Controller::update(T);
    withRelay(0, [](ApDeviceRelayBase &relay) {
        EXPECT_FALSE(relay.getDesiredOn());
        EXPECT_EQ(relay.getLastDecision(), T);
    });
}

TEST_F(ControllerTest, DecisionIsRenewedEveryTick) // keeps the failsafe renewal going
{
    createPlug(TEST_MAC);
    withRelay(0, [](ApDeviceRelayBase &relay) { ASSERT_TRUE(relay.setMode(RelayMode::FORCED_ON)); });
    Controller::update(T);
    Controller::update(T + 1000);
    withRelay(0, [](ApDeviceRelayBase &relay) { EXPECT_EQ(relay.getLastDecision(), T + 1000); });
}

TEST_F(ControllerTest, ModeChangeTakesEffectInTheNextTick)
{
    createPlug(TEST_MAC);
    withRelay(0, [](ApDeviceRelayBase &relay) { ASSERT_TRUE(relay.setMode(RelayMode::FORCED_ON)); });
    Controller::update(T);
    withRelay(0, [](ApDeviceRelayBase &relay) { ASSERT_TRUE(relay.setMode(RelayMode::FORCED_OFF)); });
    Controller::update(T + 1000);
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
    Controller::update(T);
    withRelay(0, [](ApDeviceRelayBase &relay) {
        EXPECT_TRUE(relay.getDesiredOn()) << "untouched";
        EXPECT_EQ(relay.getLastDecision(), 0u);
    });
}

TEST_F(ControllerTest, AutoStopsDecidingAfterForcedOn) // the 170 s step of the hardware test sequence
{
    createPlug(TEST_MAC);
    withRelay(0, [](ApDeviceRelayBase &relay) { ASSERT_TRUE(relay.setMode(RelayMode::FORCED_ON)); });
    Controller::update(T);
    withRelay(0, [](ApDeviceRelayBase &relay) { ASSERT_TRUE(relay.setMode(RelayMode::AUTO)); });
    Controller::update(T + 1000);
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
    Controller::update(T);
    withRelay(0, [](ApDeviceRelayBase &relay) { EXPECT_EQ(relay.getLastDecision(), 0u); });
}

TEST_F(ControllerTest, EachDeviceFollowsItsOwnMode)
{
    createPlug("8cbfeaa03301");
    createPlug("8cbfeaa03302");
    withRelay(0, [](ApDeviceRelayBase &relay) { ASSERT_TRUE(relay.setMode(RelayMode::FORCED_ON)); });
    Controller::update(T);
    withRelay(0, [](ApDeviceRelayBase &relay) { EXPECT_EQ(relay.getLastDecision(), T); });
    withRelay(1, [](ApDeviceRelayBase &relay) { EXPECT_EQ(relay.getLastDecision(), 0u); });
}

TEST_F(ControllerTest, NoDevicesNoProblem)
{
    Controller::update(T); // empty registry: nothing to do, no crash, lock released again
    ApDeviceRegistry::Lock lock;
    EXPECT_EQ(ApDeviceRegistry::getFreeSlots(), DEVICE_MAX);
}

// ---------- PROOF OF CONCEPT: DHT22 #0 -> relay of device 0 (on < 28 °C, off > 30 °C) ----------

TEST_F(ControllerTest, PocColdSwitchesOn)
{
    createPlug(TEST_MAC);
    Controller::setPocTemperature(25.0f, true);
    Controller::update(T);
    withRelay(0, [](ApDeviceRelayBase &relay) {
        EXPECT_TRUE(relay.getDesiredOn());
        EXPECT_EQ(relay.getLastDecision(), T);
    });
}

TEST_F(ControllerTest, PocHotSwitchesOff)
{
    createPlug(TEST_MAC);
    withRelay(0, [](ApDeviceRelayBase &relay) { relay.setDesiredOn(true); });
    Controller::setPocTemperature(30.5f, true);
    Controller::update(T);
    withRelay(0, [](ApDeviceRelayBase &relay) {
        EXPECT_FALSE(relay.getDesiredOn());
        EXPECT_EQ(relay.getLastDecision(), T);
    });
}

TEST_F(ControllerTest, PocBetweenTheSwitchingPointsKeepsTheLastDecision)
{
    createPlug(TEST_MAC);
    Controller::setPocTemperature(25.0f, true); // cold: on
    Controller::update(T);
    Controller::setPocTemperature(29.0f, true); // warming up, still in the band: stays on
    Controller::update(T + 1000);
    withRelay(0, [](ApDeviceRelayBase &relay) {
        EXPECT_TRUE(relay.getDesiredOn());
        EXPECT_EQ(relay.getLastDecision(), T + 1000) << "keeping is a decision too";
    });
    Controller::setPocTemperature(31.0f, true); // hot: off
    Controller::update(T + 2000);
    Controller::setPocTemperature(29.0f, true); // cooling down, in the band: stays off
    Controller::update(T + 3000);
    withRelay(0, [](ApDeviceRelayBase &relay) { EXPECT_FALSE(relay.getDesiredOn()); });
}

TEST_F(ControllerTest, PocExactlyAtTheSwitchingPointsKeeps) // < 28 on, > 30 off
{
    createPlug(TEST_MAC);
    Controller::setPocTemperature(28.0f, true);
    Controller::update(T);
    withRelay(0, [](ApDeviceRelayBase &relay) { EXPECT_FALSE(relay.getDesiredOn()); });
    withRelay(0, [](ApDeviceRelayBase &relay) { relay.setDesiredOn(true); });
    Controller::setPocTemperature(30.0f, true);
    Controller::update(T + 1000);
    withRelay(0, [](ApDeviceRelayBase &relay) { EXPECT_TRUE(relay.getDesiredOn()); });
}

TEST_F(ControllerTest, PocInvalidTemperatureDecidesNothing) // failsafe runs out
{
    createPlug(TEST_MAC);
    Controller::setPocTemperature(25.0f, false);
    Controller::update(T);
    withRelay(0, [](ApDeviceRelayBase &relay) {
        EXPECT_FALSE(relay.getDesiredOn());
        EXPECT_EQ(relay.getLastDecision(), 0u);
    });
}

TEST_F(ControllerTest, PocOnlyTouchesDeviceZero)
{
    createPlug("8cbfeaa03301");
    createPlug("8cbfeaa03302");
    Controller::setPocTemperature(25.0f, true);
    Controller::update(T);
    withRelay(0, [](ApDeviceRelayBase &relay) { EXPECT_EQ(relay.getLastDecision(), T); });
    withRelay(1, [](ApDeviceRelayBase &relay) { EXPECT_EQ(relay.getLastDecision(), 0u); });
}
