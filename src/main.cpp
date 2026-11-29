/*
 * TerraControl MainUnit
 *
 * Boot order: NVS -> System -> local sensors -> device registry -> WiFi (Soft-AP) -> NetworkWorker.
 * loop() runs the controller once per second and logs a status line per device every 10 s.
 *
 * Everything inside "TEST ONLY" blocks belongs to the hardware test of step 8 and is removed
 * once the first switching rule exists (see docs/plan-schritt-8.md, "Testsequenz").
 */

#include <Arduino.h>
#include <ArduinoJson.h>
#include <cstdarg>
#include "wifi_config.h"
#include "storage/NvsStorage.h"
#include "system/System.h"
#include "system/Logger.h"
#include "sensors/SensorManager.h"
#include "devices/ApDeviceRegistry.h"
#include "devices/ApDeviceTemplates.h"
#include "devices/ApDeviceRelayBase.h"
#include "devices/ApDeviceSensor.h"
#include "network/NetworkUtils.h"
#include "network/WiFiManager.h"
#include "network/NetworkWorker.h"
#include "control/Controller.h"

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

    // ---------- TEST ONLY: onboarding without the wizard ----------
    const char *const TEST_SHELLY_MACS[] = {TERRA_CONTOL_000_MAC_STR, TERRA_CONTOL_001_MAC_STR, TERRA_CONTOL_002_MAC_STR};

    // Onboards each test Shelly from the Plug S template - only if no device with its MAC exists.
    // create() would otherwise treat it as a duplicate, delete it and onboard it again on every
    // boot, losing mode and failsafe each time.
    void onboardTestShellies()
    {
        for (const char *mac : TEST_SHELLY_MACS)
        {
            uint8_t macBytes[MAC_LEN] = {};
            if (!NetworkUtils::macCharToBytes(macBytes, mac))
            {
                Logger::log(Logger::ErrorLevel::ERROR, "test onboarding: invalid MAC in wifi_config.h");
                continue;
            }
            ApDeviceRegistry::Lock lock; // create() requires a held lock
            if (ApDeviceRegistry::find(lock, macBytes) != nullptr)
                continue; // already onboarded
            StaticJsonDocument<2048> doc;
            if (deserializeJson(doc, ApDeviceTemplates::Shelly::PLUG_S_GEN3))
            {
                Logger::log(Logger::ErrorLevel::ERROR, "test onboarding: template not readable");
                return;
            }
            doc["mac"] = mac;
            doc["username"] = RELAY_USER;
            doc["password"] = TERRA_CONTROL_PW;
            char msg[64] = {};
            const bool created = ApDeviceRegistry::create(doc.as<JsonObjectConst>());
            snprintf(msg, sizeof(msg), "test onboarding %s: %s", mac, created ? "ok" : "failed");
            Logger::log(created ? Logger::ErrorLevel::MESSAGE : Logger::ErrorLevel::ERROR, msg);
        }
    }

    // ---------- TEST ONLY: relay of device 0 (test sequence and DHT22 proof of concept) ----------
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

#ifdef HW_TEST_SEQUENCE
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
     * With the DHT22 proof of concept active, the rule takes over again after 170 s (AUTO).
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

    // One line per device: online state, relay state and every measurement. The line is built
    // under the registry lock and logged after it is released - logging may block on a full
    // serial buffer and must not hold up the NetworkWorker or the controller.
    void logStatus(unsigned long now)
    {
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
    snprintf(msg, sizeof(msg), "TerraControl %s, free heap %u bytes", APP_VERSION, ESP.getFreeHeap());
    Logger::log(Logger::ErrorLevel::MESSAGE, msg);

    NvsStorage::init();
    if (!System::init(APP_VERSION))
        Logger::log(Logger::ErrorLevel::ERROR, "System settings could not be initialised");

    if (!SensorManager::init())
        Logger::log(Logger::ErrorLevel::WARN, "not all sensors initialised, see log");

    ApDeviceRegistry::init();

    // ---------- TEST ONLY ----------
    onboardTestShellies();
    prepareTestRelay();
    // Soft-AP with the SSID/password the Shellys know from the last test - from the gitignored
    // wifi_config.h, so the repository keeps only the factory defaults (InitalCredentials.h)
    if (!System::setDeviceName(AP_SSID) || !System::setDevicePassword(AP_WIFI_PW))
        Logger::log(Logger::ErrorLevel::ERROR, "test: AP credentials could not be set");
    // ---------- end TEST ONLY ----------

    if (!WiFiManager::initWiFi())
        Logger::log(Logger::ErrorLevel::ERROR, "Soft-AP could not be started");
    if (!NetworkWorker::start())
        Logger::log(Logger::ErrorLevel::ERROR, "NetworkWorker could not be started");

    Logger::log(Logger::ErrorLevel::MESSAGE, "setup done");
}

void loop()
{
    const unsigned long now = millis();

    static unsigned long lastTick = 0;
    if (now - lastTick >= Controller::TICK_MS)
    {
        lastTick = now;
#ifdef HW_TEST_SEQUENCE
        runTestSequence(now); // sets the mode, the controller turns it into desiredOn
#endif
        // PROOF OF CONCEPT: DHT22 #1 temperature for the hardcoded rule in the controller
        float temperature = 0.0f;
        const bool temperatureValid = SensorManager::readSensor(temperature, false, POC_SENSOR_ID, now);
        Controller::setPocTemperature(temperature, temperatureValid);
        Controller::update(now);
    }

    static unsigned long lastStatus = 0;
    if (now - lastStatus >= STATUS_LOG_MS)
    {
        lastStatus = now;
        logStatus(now);
        // PROOF OF CONCEPT: the temperature the rule decides on (cached by the sensor class, no new measurement)
        float temperature = 0.0f;
        char msg[48] = {};
        if (SensorManager::readSensor(temperature, false, POC_SENSOR_ID, now))
            snprintf(msg, sizeof(msg), "DHT22 #1 %.1f °C", temperature);
        else
            snprintf(msg, sizeof(msg), "DHT22 #1 invalid");
        Logger::log(Logger::ErrorLevel::MESSAGE, msg);
    }

    vTaskDelay(pdMS_TO_TICKS(10)); // give the CPU back between rounds
}
