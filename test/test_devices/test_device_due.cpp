// H: ApDevice - what the NetworkWorker asks every device per cycle: is a status request due
// (isStatusDue), which switch requests are due (getDueRequests), which status URI to use, and
// the confirmation after sending (confirmRequest). Pure calculations on RAM values and "now".
#include <climits>
#include "TestSupport.h"

namespace
{
    constexpr unsigned long T = 1000000; // well past boot, 0 means "never"

    class DeviceDue : public DeviceTest
    {
    protected:
        // makes the relay at idx want "on" with a fresh decision - due right away (never sent)
        static void wantOn(ApDevice &device, uint8_t idx, unsigned long now = T)
        {
            ApDeviceRelayBase *relay = relayAt(device, idx);
            ASSERT_NE(relay, nullptr) << "no relay at position " << int(idx);
            relay->setDesiredOn(true);
            relay->setLastDecision(now);
            device.setOnline(true, now); // offline devices only get status requests
        }
        static void reportOnline(ApDevice &device, unsigned long now)
        {
            JsonDoc doc;
            ASSERT_TRUE(device.applyResponse(parse(doc, PLUG_S_GEN3_STATUS), now));
        }
        // onboarding JSON with <relays> switch outputs, like a power strip without measurements
        static JsonObject strip(JsonDoc &doc, uint8_t relays)
        {
            JsonObject data = doc.to<JsonObject>();
            data["type"] = "Shelly Gen2/3";
            JsonArray entities = data.createNestedArray("entities");
            for (uint8_t i = 0; i < relays; i++)
            {
                JsonObject relay = entities.createNestedObject();
                relay["type"] = "Shelly Gen3 Relay";
                relay["name"] = "Relay";
                relay["output"] = i;
            }
            return addCredentials(data);
        }
        ApDeviceRequest requests[MAX_REQUESTS_PER_DEVICE];
    };
}

// ---------- isStatusDue() ----------

TEST_F(DeviceDue, StatusDueRightAfterBoot) // lastTry == 0: never tried, do not wait
{
    DevicePtr plug = onboardPlugS();
    ASSERT_NE(plug, nullptr);
    EXPECT_TRUE(plug->isStatusDue(5000));
}

TEST_F(DeviceDue, OnlineDeviceIsDueAfterUpdateTime)
{
    DevicePtr plug = onboardPlugS();
    ASSERT_NE(plug, nullptr);
    reportOnline(*plug, T);
    plug->setLastTry(T);
    EXPECT_FALSE(plug->isStatusDue(T + DEFAULT_UPDATE_TIME_MS - 1));
    EXPECT_TRUE(plug->isStatusDue(T + DEFAULT_UPDATE_TIME_MS));
}

TEST_F(DeviceDue, OnlineDeviceFollowsTheConfiguredUpdateTime)
{
    DevicePtr plug = onboardPlugS();
    ASSERT_NE(plug, nullptr);
    ASSERT_TRUE(plug->setUpdateTime(5000));
    reportOnline(*plug, T);
    plug->setLastTry(T);
    EXPECT_FALSE(plug->isStatusDue(T + 4999));
    EXPECT_TRUE(plug->isStatusDue(T + 5000));
}

TEST_F(DeviceDue, OfflineDeviceWaitsForOfflineRetry) // a dead Shelly must not block every cycle
{
    DevicePtr plug = onboardPlugS();
    ASSERT_NE(plug, nullptr);
    plug->setLastTry(T); // tried, but never answered -> offline
    ASSERT_FALSE(plug->isOnline());
    EXPECT_FALSE(plug->isStatusDue(T + DEFAULT_UPDATE_TIME_MS));
    EXPECT_FALSE(plug->isStatusDue(T + OFFLINE_RETRY_MS - 1));
    EXPECT_TRUE(plug->isStatusDue(T + OFFLINE_RETRY_MS));
}

TEST_F(DeviceDue, DeviceGoingOfflineSwitchesToOfflineRetry)
{
    DevicePtr plug = onboardPlugS();
    ASSERT_NE(plug, nullptr);
    reportOnline(*plug, T);
    plug->setOnline(false, T);
    plug->setLastTry(T);
    EXPECT_FALSE(plug->isStatusDue(T + DEFAULT_UPDATE_TIME_MS));
    EXPECT_TRUE(plug->isStatusDue(T + OFFLINE_RETRY_MS));
}

TEST_F(DeviceDue, StatusDueAcrossOverflow)
{
    DevicePtr plug = onboardPlugS();
    ASSERT_NE(plug, nullptr);
    reportOnline(*plug, T);
    plug->setLastTry(ULONG_MAX - 999); // 1000 ms before the wrap
    EXPECT_FALSE(plug->isStatusDue(DEFAULT_UPDATE_TIME_MS - 1001));
    EXPECT_TRUE(plug->isStatusDue(DEFAULT_UPDATE_TIME_MS - 1000));
}

// ---------- getDueRequests() ----------

TEST_F(DeviceDue, NothingDueWithoutDecision)
{
    DevicePtr plug = onboardPlugS();
    ASSERT_NE(plug, nullptr);
    EXPECT_EQ(plug->getDueRequests(T, requests, MAX_REQUESTS_PER_DEVICE), 0);
}

TEST_F(DeviceDue, PlugSDeliversOnlyTheRelayRequest) // measurement entities never deliver one
{
    DevicePtr plug = onboardPlugS();
    ASSERT_NE(plug, nullptr);
    wantOn(*plug, 0);
    ASSERT_EQ(plug->getDueRequests(T, requests, MAX_REQUESTS_PER_DEVICE), 1);
    EXPECT_STREQ(requests[0].uri, "rpc/Switch.Set?id=0&on=true&toggle_after=300");
    EXPECT_EQ(requests[0].entityIdx, 0);
}

// The worker asks "anything due?" with both questions - a pending switch request counts even
// if the status timer has not run out yet; GetStatus follows the switch request anyway.
TEST_F(DeviceDue, SwitchDueWhileStatusIsNot)
{
    DevicePtr plug = onboardPlugS();
    ASSERT_NE(plug, nullptr);
    reportOnline(*plug, T);
    plug->setLastTry(T);
    wantOn(*plug, 0, T + 1000);
    EXPECT_FALSE(plug->isStatusDue(T + 1000));
    EXPECT_EQ(plug->getDueRequests(T + 1000, requests, MAX_REQUESTS_PER_DEVICE), 1);
}

// An entity that cannot be loaded stays nullptr at its position - the entities behind it must
// still be asked (a "break" there would silently stop switching every following relay).
TEST_F(DeviceDue, UnloadableEntityDoesNotHideTheFollowingRelays)
{
    {
        JsonDoc doc;
        JsonObject data = strip(doc, 3);
        ASSERT_NE(onboard(0, data), nullptr); // object deleted, NVS stays
    }
    FakeNvs::setInt(NS0, "e0_type", 99); // unknown type, e.g. after a firmware rollback
    DevicePtr device = recover(0);
    ASSERT_NE(device, nullptr);
    ASSERT_EQ(device->getEntity(0), nullptr);
    wantOn(*device, 2);
    ASSERT_EQ(device->getDueRequests(T, requests, MAX_REQUESTS_PER_DEVICE), 1);
    EXPECT_EQ(requests[0].entityIdx, 2);
    EXPECT_STREQ(requests[0].uri, "rpc/Switch.Set?id=2&on=true&toggle_after=300");
}

TEST_F(DeviceDue, SeveralRelaysDeliverOneRequestEach)
{
    JsonDoc doc;
    DevicePtr device = onboard(0, strip(doc, 4));
    ASSERT_NE(device, nullptr);
    wantOn(*device, 1);
    wantOn(*device, 3);
    ASSERT_EQ(device->getDueRequests(T, requests, MAX_REQUESTS_PER_DEVICE), 2);
    EXPECT_EQ(requests[0].entityIdx, 1);
    EXPECT_EQ(requests[1].entityIdx, 3);
}

TEST_F(DeviceDue, MaxIsNeverExceeded) // the rest follows in the next cycle
{
    JsonDoc doc;
    DevicePtr device = onboard(0, strip(doc, 7));
    ASSERT_NE(device, nullptr);
    for (uint8_t i = 0; i < 7; i++)
        wantOn(*device, i);
    ASSERT_EQ(device->getDueRequests(T, requests, MAX_REQUESTS_PER_DEVICE), MAX_REQUESTS_PER_DEVICE);
    for (uint8_t i = 0; i < MAX_REQUESTS_PER_DEVICE; i++)
        EXPECT_EQ(requests[i].entityIdx, i);
}

TEST_F(DeviceDue, MaxZeroWritesNothing)
{
    DevicePtr plug = onboardPlugS();
    ASSERT_NE(plug, nullptr);
    wantOn(*plug, 0);
    requests[0].entityIdx = 42;
    EXPECT_EQ(plug->getDueRequests(T, requests, 0), 0);
    EXPECT_EQ(requests[0].entityIdx, 42) << "max 0 must not touch the array";
}

// ---------- getStatusRequest() ----------

TEST_F(DeviceDue, ShellyStatusRequest)
{
    DevicePtr plug = onboardPlugS();
    ASSERT_NE(plug, nullptr);
    char uri[REQUEST_URI_LEN] = {};
    ASSERT_TRUE(plug->getStatusRequest(uri, sizeof(uri)));
    EXPECT_STREQ(uri, "rpc/Shelly.GetStatus");
}

TEST_F(DeviceDue, UnknownDeviceTypeHasNoStatusRequest) // worker skips it, never marks it offline
{
    {
        DevicePtr plug = onboardPlugS();
        ASSERT_NE(plug, nullptr);
    }
    FakeNvs::setInt(NS0, "devType", 200); // type this firmware does not know
    DevicePtr device = recover(0);
    ASSERT_NE(device, nullptr);
    char uri[REQUEST_URI_LEN] = {};
    EXPECT_FALSE(device->getStatusRequest(uri, sizeof(uri)));
}

// ---------- confirmRequest() ----------

TEST_F(DeviceDue, ConfirmRequestReachesTheRelay)
{
    DevicePtr plug = onboardPlugS();
    ASSERT_NE(plug, nullptr);
    wantOn(*plug, 0);
    ASSERT_EQ(plug->getDueRequests(T, requests, MAX_REQUESTS_PER_DEVICE), 1);
    plug->confirmRequest(requests[0], T);
    EXPECT_EQ(relayAt(*plug, 0)->getLastSwitchSent(), T);
    EXPECT_EQ(plug->getDueRequests(T + 1000, requests, MAX_REQUESTS_PER_DEVICE), 0) << "not resent right away";
}

TEST_F(DeviceDue, ConfirmRequestWithInvalidPositionDoesNothing)
{
    DevicePtr plug = onboardPlugS();
    ASSERT_NE(plug, nullptr);
    ApDeviceRequest request;
    request.entityIdx = 200; // beyond the entity list
    plug->confirmRequest(request, T);
    request.entityIdx = 1; // a measurement entity
    plug->confirmRequest(request, T);
    EXPECT_EQ(relayAt(*plug, 0)->getLastSwitchSent(), 0u);
}
