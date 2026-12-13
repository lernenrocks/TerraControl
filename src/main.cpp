/*
 * TerraControl MainUnit
 *
 * Boot order: NVS -> System -> local sensors -> device registry -> WiFi (Soft-AP) -> NetworkWorker.
 * loop(): clock update and controller (once per second) always run; the console output (status
 * log every 10 s) sits in its own functions, commented out separately for tests.
 *
 * "TEST ONLY": the hardware test sequence (-D HW_TEST_SEQUENCE, mandatory for every new relay
 * type). "PROOF OF CONCEPT": the hardcoded DHT22 rule, replaced by the switching rules.
 * Devices and AP credentials come from the NVS (onboarded before; wizard follows later).
 */

#include <cinttypes> // PRIu32/PRIx32: printf format for uint32_t (long on the new toolchain)
#include <Arduino.h>
#include <cstdarg>
#include "storage/NvsStorage.h"
#include "system/System.h"
#include "common/Logger.h"
#include "common/HardwareVariant.h"
#include "sensors/SensorManager.h"
//#include "sensors/SoilMoisture.h" // calibration keys - only for the one-time calibration in setup()
#include "devices/ApDeviceRegistry.h"
#include "devices/ApDeviceRelayBase.h"
#include "devices/ApDeviceSensor.h"
#include "network/WiFiManager.h"
#include "network/NetworkWorker.h"
#include "control/Controller.h"
#include "system/Clock.h"
//#include "wifi_config.h" // gitignored: WIFI_SSID, WIFI_PW - only for the one-time STA lines in setup()

#define APP_VERSION "0.1"

namespace
{
    constexpr unsigned long STATUS_LOG_MS = 10000;
    constexpr size_t STATUS_LINE_LEN = 512; // one line per device, a power strip needs the room
    constexpr uint8_t POC_SENSOR_ID = 2;    // PROOF OF CONCEPT: DHT22 #1 (GPIO 25) temperature (SensorManager id)

    // appends formatted text to a fixed buffer, never writes past its end (truncates instead)
    void appendf(char *buffer, size_t len, const char *format, ...)
    {
        const size_t used = strlen(buffer);
        if (used + 1 >= len)
            return;
        va_list args;
        va_start(args, format);
        vsnprintf(buffer + used, len - used, format, args);
        va_end(args);
    }

    // ---------- TEST ONLY: hardware test sequence for the relay of device 0 ----------
#ifdef HW_TEST_SEQUENCE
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

    void prepareTestRelay()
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

    /*
     * Hardware test sequence for the relay of device 0 - enable with -D HW_TEST_SEQUENCE in
     * platformio.ini. Mandatory for every new relay type and after a firmware/manufacturer
     * change (CLAUDE.md "Integrationstests"): switching model B only works if a repeated
     * "Switch.Set on" restarts the relay's own auto-off timer (Shelly: toggle_after).
     *
     * Parameters
     *   device 0, entity position 0, failsafe 30 s (set in prepareTestRelay(), mode AUTO at boot)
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
     * The DHT22 proof of concept is switched off while HW_TEST_SEQUENCE is set (runController()),
     * so AUTO really means "no decision".
     */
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

    void runTestSequence(unsigned long now)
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
#endif // HW_TEST_SEQUENCE
    // ---------- end TEST ONLY ----------

    // TEST ONLY: local -> UTC conversion with the configured time zone (expected values for CET/CEST)
    void testTimeConversion()
    {
        struct Case
        {
            Clock::Time local;
            const char *expected;
        };
        const Case cases[] = {
            {{2026, 1, 15, 8, 0, 0}, "07:00 UTC"},
            {{2026, 7, 15, 8, 0, 0}, "06:00 UTC"},
            {{2026, 3, 29, 2, 30, 0}, "01:30 UTC (gap)"},
            {{2026, 10, 25, 2, 30, 0}, "01:30 UTC (doubled hour)"},
            {{2026, 2, 31, 8, 0, 0}, "rejected"},
            {{2026, 1, 15, 25, 0, 0}, "rejected"},
        };
        for (const Case &c : cases)
        {
            time_t utc = 0;
            char msg[96] = {};
            if (Clock::localToUtc(c.local, utc))
            {
                tm t = {};
                gmtime_r(&utc, &t);
                snprintf(msg, sizeof(msg), "TEST %04u-%02u-%02u %02u:%02u local -> %02d:%02d UTC, expected %s",
                         c.local.year, c.local.month, c.local.day, c.local.hour, c.local.minute,
                         t.tm_hour, t.tm_min, c.expected);
            }
            else
                snprintf(msg, sizeof(msg), "TEST %04u-%02u-%02u %02u:%02u local -> rejected, expected %s",
                         c.local.year, c.local.month, c.local.day, c.local.hour, c.local.minute, c.expected);
            Logger::log(Logger::ErrorLevel::MESSAGE, msg);
        }
    }

    // Controller tick every TICK_MS: PoC temperature, decision.
    void runController(unsigned long now)
    {
        static unsigned long lastTick = 0;
        if (now - lastTick < Controller::TICK_MS)
            return;
        lastTick = now;
        // PROOF OF CONCEPT: DHT22 #1 temperature for the hardcoded rule in the controller
        float temperature = 0.0f;
        bool temperatureValid = SensorManager::readSensor(temperature, false, POC_SENSOR_ID, now);
#ifdef HW_TEST_SEQUENCE
        // TEST ONLY: no temperature rule during the relay test - in AUTO the controller then
        // decides nothing, exactly the "failed sensor" case the sequence checks after 170 s
        temperatureValid = false;
#endif
        Controller::setPocTemperature(temperature, temperatureValid);
        Controller::update(now);
    }

    // Every STATUS_LOG_MS one line with all local sensors of the hardware variant. An invalid
    // sensor shows its last reading in brackets: nan = DHT22 does not answer, 0 or 4095 = analog
    // pin at the rail, any other analog value = not calibrated.
    void logSensors(unsigned long now)
    {
        static unsigned long lastLog = 0;
        if (now - lastLog < STATUS_LOG_MS)
            return;
        lastLog = now;
        char line[STATUS_LINE_LEN] = "sensors";
        for (const SensorDefinition &def : SENSORS)
        {
            float value = 0.0f;
            const bool valid = SensorManager::readSensor(value, false, def.sensorId, now);
            appendf(line, sizeof(line), valid ? " | %u (pin %u) %.1f" : " | %u (pin %u) invalid (%.1f)",
                    def.sensorId, def.pin, value);
        }
        Logger::log(Logger::ErrorLevel::MESSAGE, line);
    }

    // Every STATUS_LOG_MS one line per device: online state, relay state and every measurement.
    // The line is built under the registry lock and logged after it is released - logging may
    // block on a full serial buffer and must not hold up the NetworkWorker or the controller.
    void logStatus(unsigned long now)
    {
        static unsigned long lastLog = 0;
        if (now - lastLog < STATUS_LOG_MS)
            return;
        lastLog = now;
        for (uint8_t id = 0; id < DEVICE_MAX; id++)
        {
            char line[STATUS_LINE_LEN] = {};
            {
                ApDeviceRegistry::Lock lock;
                ApDevice *device = ApDeviceRegistry::find(lock, id);
                if (device == nullptr)
                    continue;
                appendf(line, sizeof(line), "dev %u %s", id, device->isOnline() ? "online" : "OFFLINE");
                if (device->getLastSeen() == 0)
                    appendf(line, sizeof(line), " (never seen)");
                else
                    appendf(line, sizeof(line), " (seen %lus ago)", (now - device->getLastSeen()) / 1000);

                for (uint8_t idx = 0; idx < device->getEntityCount(); idx++)
                {
                    EntityBase *entity = device->getEntity(idx);
                    if (entity == nullptr)
                    {
                        appendf(line, sizeof(line), " | e%u not loaded", idx);
                        continue;
                    }
                    char name[ENTITY_NAME_LEN] = {};
                    entity->getName(name, sizeof(name));
                    if (ApDeviceRelayBase *relay = entity->as<ApDeviceRelayBase>())
                    {
                        appendf(line, sizeof(line), " | %s actual=%s desired=%s %s", name,
                                relay->getActualOn() ? "on" : "off", relay->getDesiredOn() ? "on" : "off",
                                relayModeToString(relay->getMode()));
                    }
                    else if (ApDeviceSensor *sensor = entity->as<ApDeviceSensor>())
                    {
                        float value = 0;
                        if (sensor->read(value, false))
                            appendf(line, sizeof(line), " | %s %.*f %s", name, sensor->getPrecision(), value, sensor->getUnit());
                        else
                            appendf(line, sizeof(line), " | %s invalid", name);
                    }
                }
            }
            Logger::log(Logger::ErrorLevel::MESSAGE, line);
        }
    }
}

void setup()
{
    Serial.begin(115200);
    delay(2000); // time to open the serial monitor

    char msg[64] = {};
    snprintf(msg, sizeof(msg), "TerraControl %s, free heap %" PRIu32 " bytes", APP_VERSION, ESP.getFreeHeap());
    Logger::log(Logger::ErrorLevel::MESSAGE, msg);
    // which sensor table this firmware was built with (common/HardwareVariant.h)
    snprintf(msg, sizeof(msg), "Variant %s / %08" PRIX32, VARIANT_NAME, VARIANT_CHECKSUM);
    Logger::log(Logger::ErrorLevel::MESSAGE, msg);

    NvsStorage::init();
    if (!System::init(APP_VERSION))
        Logger::log(Logger::ErrorLevel::ERROR, "System settings could not be initialised");
    {
        // System first: the time zone comes from its settings (Clock copies it)
        char timeZone[SYSTEM_TIME_ZONE_LEN] = {};
        if (!System::getTimeZone(timeZone, sizeof(timeZone)))
            Logger::log(Logger::ErrorLevel::WARN, "time zone not readable, using UTC");
        Clock::init(timeZone);
    }
    // testTimeConversion(); // TEST ONLY: conversion local -> UTC, comment out after the hardware test
    // one-time: STA credentials into the NVS - comment out after the first run (and the include)
  //  if (!System::setStaSsid(WIFI_SSID) || !System::setStaPassword(WIFI_PW) || !System::setStaMode(true))
  //      Logger::log(Logger::ErrorLevel::WARN, "STA credentials could not be stored");

    if (!SensorManager::init())
        Logger::log(Logger::ErrorLevel::WARN, "not all sensors initialised, see log");
    /*{
        // one-time: soil moisture calibration (sensorId 8) into the NVS - comment out after the first run
        StaticJsonDocument<64> calibration;
        calibration[CALIBRATE_KEY_DRY] = 3080.0f;
        calibration[CALIBRATE_KEY_WET] = 1220.0f;
        const bool stored = SensorManager::calibrateSensorHardware(calibration.as<JsonObjectConst>(), 8);
        Logger::log(stored ? Logger::ErrorLevel::MESSAGE : Logger::ErrorLevel::ERROR,
                    stored ? "soil moisture calibration stored" : "soil moisture calibration NOT stored");
    }
    */

    ApDeviceRegistry::init();

#ifdef HW_TEST_SEQUENCE
    prepareTestRelay(); // TEST ONLY: failsafe 30 s and mode AUTO for the test sequence
#endif

    if (!WiFiManager::initWiFi())
        Logger::log(Logger::ErrorLevel::ERROR, "Soft-AP could not be started");
    if (!NetworkWorker::start())
        Logger::log(Logger::ErrorLevel::ERROR, "NetworkWorker could not be started");
    if (System::isStaMode() && System::isNtpEnabled())
    {
        char server[SYSTEM_NTP_SERVER_LEN] = {};
        if (System::getNtpServer(server, sizeof(server)))
            Clock::startNtp(server); // Clock copies the name, the buffer may go away
        else
            Logger::log(Logger::ErrorLevel::WARN, "NTP server not readable, NTP not started");
    }
    Logger::log(Logger::ErrorLevel::MESSAGE, "setup done");
}

void loop()
{
    const unsigned long now = millis();
    Clock::update(now);
#ifdef HW_TEST_SEQUENCE
    runTestSequence(now); // TEST ONLY: sets the mode, the controller turns it into desiredOn
#endif
    runController(now);
    // console output only - each line has its own timer, comment out to silence it
    // logStatus(now);
    logSensors(now);
    vTaskDelay(pdMS_TO_TICKS(10)); // give the CPU back between rounds
}
