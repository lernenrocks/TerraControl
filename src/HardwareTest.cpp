#ifdef HW_TEST_SEQUENCE
#include "HardwareTest.h"

#include <cstdint>
#include <cstdio>

#include "common/Logger.h"
#include "devices/ApDeviceRegistry.h"
#include "devices/ApDeviceRelayBase.h"

/*
 * Hardware test sequence for the relay of device 0 - enable with -D HW_TEST_SEQUENCE in
 * platformio.ini. Mandatory for every new relay type and after a firmware/manufacturer
 * change (CLAUDE.md "Integrationstests"): switching model B only works if a repeated
 * "Switch.Set on" restarts the relay's own auto-off timer (Shelly: toggle_after).
 *
 * Parameters
 *   device 0, entity position 0, failsafe 30 s (set in prepareRelay(), mode AUTO at boot)
 *   renewal every failsafe/2 = 15 s, controller tick 1 s, decision valid for 10 s
 *   times are millis() since boot; a log line with the HTTP status for every switch request
 *
 * Expected behaviour (check in the log and on the load)
 *     0 s  AUTO        nothing is switched, devices come online (~30 s after a MainUnit
 *                      restart, the Shellys have to reconnect to the AP)
 *    30 s  FORCED_ON   "switch ...on=true&toggle_after=30 -> 200", actual=on
 *  30-120 s            stays on for 90 s although the failsafe is 30 s: one renewal
 *                      ("switch ...on=true") about every 15 s  -> renewal restarts the timer
 *   120 s  FORCED_OFF  "switch ...on=false -> 200", actual=off
 *   150 s  FORCED_ON   on again
 *   170 s  AUTO        no decision any more (as with a failed sensor): after 10 s no renewal,
 *                      the relay drops by itself within 30 s of the last renewal (~200 s)
 *                      WITHOUT an "on=false" request in the log; actual=off, desired stays on
 *  >200 s              stays off, nothing switches on again
 *
 * The relay must not have a schedule, only then AUTO really means "no decision".
 */
namespace
{
    constexpr uint8_t TEST_DEVICE = 0;
    constexpr int TEST_FAILSAFE_SEC = 30; // minimum - toggle_after drops the relay quickly in the test

    ApDeviceRelayBase *testRelay(const ApDeviceRegistry::Lock &lock)
    {
        ApDevice *device = ApDeviceRegistry::find(lock, TEST_DEVICE);
        if (device == nullptr)
            return nullptr;
        EntityBase *entity = device->getEntity(0);
        return entity ? entity->as<ApDeviceRelayBase>() : nullptr;
    }

    struct TestStep
    {
        unsigned long atMs; // millis() since boot
        RelayMode mode;
    };
    constexpr TestStep TEST_SEQUENCE[] = {
        {30000, RelayMode::FORCED_ON},   // switch on
        {120000, RelayMode::FORCED_OFF}, // stays on until here only through renewals
        {150000, RelayMode::FORCED_ON},  // on again
        {170000, RelayMode::AUTO},       // no decision any more -> no renewal -> off by itself
    };
}

namespace HardwareTest
{
    void prepareRelay()
    {
        ApDeviceRegistry::Lock lock;
        ApDeviceRelayBase *relay = testRelay(lock);
        if (relay == nullptr)
        {
            Logger::log(Logger::ErrorLevel::WARN, "test: no relay at device 0, position 0");
            return;
        }
        // the mode lives in the NVS - always start the sequence from AUTO
        if (!relay->setFailsafeSeconds(TEST_FAILSAFE_SEC) || !relay->setMode(RelayMode::AUTO))
            Logger::log(Logger::ErrorLevel::WARN, "test: could not prepare the relay");
    }

    void run(unsigned long now)
    {
        static size_t next = 0;
        if (next >= sizeof(TEST_SEQUENCE) / sizeof(TEST_SEQUENCE[0]) || now < TEST_SEQUENCE[next].atMs)
            return;
        const RelayMode mode = TEST_SEQUENCE[next].mode;
        bool done = false;
        {
            ApDeviceRegistry::Lock lock;
            ApDeviceRelayBase *relay = testRelay(lock);
            done = relay != nullptr && relay->setMode(mode); // same path as the ApiWorker later
        }
        char msg[64] = {};
        snprintf(msg, sizeof(msg), "test sequence: mode %s %s", relayModeToString(mode), done ? "set" : "FAILED");
        Logger::log(done ? Logger::ErrorLevel::MESSAGE : Logger::ErrorLevel::WARN, msg);
        next++;
    }
}
#endif // HW_TEST_SEQUENCE
