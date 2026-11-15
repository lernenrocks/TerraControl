// G: ApDeviceRelayBase::getDueRequest() - switching model B. Decides from desiredOn/actualOn and
// the timestamps whether a switch request is due. Pure calculation: every case only sets RAM
// values and passes "now", no NVS, no network, no millis().
#include <climits>
#include "TestSupport.h"

namespace
{
    // Well past boot: a timestamp of 0 means "never", so the regular cases stay clear of it.
    constexpr unsigned long T = 1000000;

    class RelayDue : public DeviceTest
    {
    protected:
        void SetUp() override
        {
            DeviceTest::SetUp();
            device = onboardPlugS();
            ASSERT_NE(device, nullptr);
            relay = relayAt(*device, 0);
            ASSERT_NE(relay, nullptr);
        }
        // actualOn is only set from a device response - same path as in operation
        void reportActual(bool on)
        {
            JsonDoc doc;
            JsonObject status = parse(doc, PLUG_S_GEN3_STATUS);
            status["switch:0"]["output"] = on;
            ASSERT_TRUE(relay->applyResponse(status));
        }
        bool due(unsigned long now)
        {
            request = ApDeviceRequest{};
            return relay->getDueRequest(now, request);
        }
        DevicePtr device;
        ApDeviceRelayBase *relay = nullptr;
        ApDeviceRequest request;
    };

    constexpr char URI_ON[] = "rpc/Switch.Set?id=0&on=true&toggle_after=300";
    constexpr char URI_OFF[] = "rpc/Switch.Set?id=0&on=false";
}

// ---------- reboot rule: no decision since boot -> no request in any direction ----------

TEST_F(RelayDue, NoDecisionSinceBootNoSwitchOn)
{
    relay->setDesiredOn(true);
    reportActual(false);
    EXPECT_FALSE(due(T));
}

TEST_F(RelayDue, NoDecisionSinceBootNoSwitchOff)
{
    reportActual(true); // desiredOn is false after boot - only a start value, never switch off
    EXPECT_FALSE(due(T));
}

// ---------- switch on ----------

TEST_F(RelayDue, SwitchOnWhenWantedAndOff)
{
    relay->setDesiredOn(true);
    relay->setLastDecision(T);
    reportActual(false);
    relay->setLastSwitchSent(T - RETRY_PAUSE_MS);
    ASSERT_TRUE(due(T));
    EXPECT_STREQ(request.uri, URI_ON);
    EXPECT_EQ(request.entityIdx, 0);
}

TEST_F(RelayDue, SwitchOnAtFreshnessLimit) // <= : exactly DECISION_MAX_AGE_MS is still fresh
{
    relay->setDesiredOn(true);
    relay->setLastDecision(T);
    reportActual(false);
    relay->setLastSwitchSent(T - RETRY_PAUSE_MS);
    EXPECT_TRUE(due(T + DECISION_MAX_AGE_MS));
}

TEST_F(RelayDue, NoSwitchOnWhenDecisionStale) // sensor invalid -> controller silent -> never switch on
{
    relay->setDesiredOn(true);
    relay->setLastDecision(T);
    reportActual(false);
    relay->setLastSwitchSent(T - RETRY_PAUSE_MS);
    EXPECT_FALSE(due(T + DECISION_MAX_AGE_MS + 1));
}

TEST_F(RelayDue, SwitchOnWaitsForRetryPause) // relay did not follow: resend only after the pause
{
    relay->setDesiredOn(true);
    reportActual(false);
    relay->setLastSwitchSent(T);
    relay->setLastDecision(T + RETRY_PAUSE_MS - 1);
    EXPECT_FALSE(due(T + RETRY_PAUSE_MS - 1));
    relay->setLastDecision(T + RETRY_PAUSE_MS);
    EXPECT_TRUE(due(T + RETRY_PAUSE_MS));
}

// ---------- switch off ----------

TEST_F(RelayDue, SwitchOffWhenUnwantedAndOn)
{
    relay->setDesiredOn(false);
    relay->setLastDecision(T);
    reportActual(true);
    relay->setLastSwitchSent(T - RETRY_PAUSE_MS);
    ASSERT_TRUE(due(T));
    EXPECT_STREQ(request.uri, URI_OFF);
    EXPECT_EQ(request.entityIdx, 0);
}

TEST_F(RelayDue, SwitchOffEvenWhenDecisionStale) // safe direction: freshness does not matter
{
    relay->setDesiredOn(false);
    relay->setLastDecision(T);
    reportActual(true);
    relay->setLastSwitchSent(T);
    EXPECT_TRUE(due(T + 60000));
}

TEST_F(RelayDue, SwitchOffWaitsForRetryPause)
{
    relay->setDesiredOn(false);
    reportActual(true);
    relay->setLastSwitchSent(T);
    relay->setLastDecision(T + RETRY_PAUSE_MS - 1);
    EXPECT_FALSE(due(T + RETRY_PAUSE_MS - 1));
    EXPECT_TRUE(due(T + RETRY_PAUSE_MS));
}

TEST_F(RelayDue, NothingWhenOffAndUnwanted)
{
    relay->setDesiredOn(false);
    relay->setLastDecision(T);
    reportActual(false);
    EXPECT_FALSE(due(T + 600000));
}

// ---------- renew failsafe (toggle_after) ----------

TEST_F(RelayDue, RenewAtHalfTheFailsafe) // default 300 s -> renew after 150 s
{
    relay->setDesiredOn(true);
    reportActual(true);
    relay->setLastSwitchSent(T);
    relay->setLastDecision(T + 149999);
    EXPECT_FALSE(due(T + 149999));
    relay->setLastDecision(T + 150000);
    ASSERT_TRUE(due(T + 150000));
    EXPECT_STREQ(request.uri, URI_ON); // same request as switching on - restarts toggle_after
}

TEST_F(RelayDue, RenewFollowsTheConfiguredFailsafe)
{
    ASSERT_TRUE(relay->setFailsafeSeconds(90));
    relay->setDesiredOn(true);
    reportActual(true);
    relay->setLastSwitchSent(T);
    relay->setLastDecision(T + 44999);
    EXPECT_FALSE(due(T + 44999));
    relay->setLastDecision(T + 45000);
    ASSERT_TRUE(due(T + 45000));
    EXPECT_STREQ(request.uri, "rpc/Switch.Set?id=0&on=true&toggle_after=90");
}

TEST_F(RelayDue, NoRenewWhenDecisionStale) // the 18.10. safety rule: relay drops via toggle_after
{
    relay->setDesiredOn(true);
    reportActual(true);
    relay->setLastSwitchSent(T);
    relay->setLastDecision(T + 150000 - DECISION_MAX_AGE_MS - 1);
    EXPECT_FALSE(due(T + 150000));
}

TEST_F(RelayDue, NothingWhenOnAndRenewNotDue)
{
    relay->setDesiredOn(true);
    reportActual(true);
    relay->setLastSwitchSent(T);
    relay->setLastDecision(T + RETRY_PAUSE_MS);
    EXPECT_FALSE(due(T + RETRY_PAUSE_MS)); // retry pause over, but renewal is not
}

// ---------- right after boot: lastSwitchSent == 0 means "never sent", not "sent at 0 ms" ----------

// MainUnit restarts while the heater runs with e.g. 60 s toggle_after left. The controller
// decides "on" after a few seconds - the relay must renew at once, otherwise toggle_after runs
// out and the heater goes off and on again (integration test "Neustart ... kein Aus/An").
TEST_F(RelayDue, AfterBootRunningRelayRenewsAtOnce)
{
    relay->setDesiredOn(true);
    reportActual(true);
    relay->setLastDecision(5000); // 5 s uptime, lastSwitchSent still 0
    EXPECT_TRUE(due(5000));
}

TEST_F(RelayDue, AfterBootSwitchOnWithoutWaitingForThePause)
{
    relay->setDesiredOn(true);
    reportActual(false);
    relay->setLastDecision(5000);
    EXPECT_TRUE(due(5000));
}

// ---------- millis() overflow: now - t stays correct across the wrap ----------
// Note: unsigned long is 64 bit on the PC and 32 bit on the ESP32 - ULONG_MAX covers both.

TEST_F(RelayDue, RenewAcrossOverflow)
{
    relay->setDesiredOn(true);
    reportActual(true);
    relay->setLastSwitchSent(ULONG_MAX - 999); // 1000 ms before the wrap
    relay->setLastDecision(148999);
    EXPECT_FALSE(due(148999)); // 149999 ms elapsed
    relay->setLastDecision(149000);
    EXPECT_TRUE(due(149000)); // 150000 ms elapsed
}

TEST_F(RelayDue, FreshnessAcrossOverflow)
{
    relay->setDesiredOn(true);
    reportActual(false);
    relay->setLastSwitchSent(ULONG_MAX - 99999);
    relay->setLastDecision(ULONG_MAX - 499); // 500 ms before the wrap
    EXPECT_TRUE(due(DECISION_MAX_AGE_MS - 500));      // exactly DECISION_MAX_AGE_MS elapsed
    EXPECT_FALSE(due(DECISION_MAX_AGE_MS - 500 + 1)); // one ms too old
}

// ---------- confirmRequest() and other entities ----------

TEST_F(RelayDue, ConfirmRequestSetsLastSwitchSent)
{
    relay->confirmRequest(T);
    EXPECT_EQ(relay->getLastSwitchSent(), T);
}

TEST_F(RelayDue, ConfirmedSwitchOnIsNotResentAtOnce) // sent, but the status still says "off"
{
    relay->setDesiredOn(true);
    relay->setLastDecision(T);
    reportActual(false);
    relay->setLastSwitchSent(T - RETRY_PAUSE_MS);
    ASSERT_TRUE(due(T));
    relay->confirmRequest(T);
    relay->setLastDecision(T + 1000);
    EXPECT_FALSE(due(T + 1000));
}

TEST_F(RelayDue, SensorEntityIsNeverDue) // EntityBase default
{
    ApDeviceSensor *power = sensorAt(*device, 1);
    ASSERT_NE(power, nullptr);
    ApDeviceRequest req;
    EXPECT_FALSE(power->getDueRequest(T, req));
}
