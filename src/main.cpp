/*
 * TerraControl MainUnit
 *
 * Boot order: NVS -> System -> local sensors -> device registry -> Controller ->
 * WiFi (Soft-AP) -> NetworkWorker.
 * loop(): clock update and controller (once per second), console output.
 * Devices and AP credentials come from the NVS (onboarded before; wizard follows later).
 *
 * Build switches (platformio.ini): HW_TEST_SEQUENCE (HardwareTest.h), ONE_TIME_SETUP (OneTimeSetup.h)
 */

#include <cinttypes> // PRIu32/PRIx32: printf format for uint32_t (long on the new toolchain)
#include <optional>
#include <Arduino.h>

#include "HardwareTest.h"
#include "OneTimeSetup.h"
#include "StatusLog.h"
#include "common/HardwareVariant.h"
#include "common/Logger.h"
#include "control/Controller.h"
#include "control/EntryList.h" // SECONDS_PER_DAY
#include "devices/ApDeviceRegistry.h"
#include "network/NetworkWorker.h"
#include "network/WiFiManager.h"
#include "sensors/SensorManager.h"
#include "storage/NvsStorage.h"
#include "system/Clock.h"
#include "system/System.h"

#define APP_VERSION "0.1"

namespace
{
    // Controller tick every TICK_MS.
    void runController(unsigned long now)
    {
        static unsigned long lastTick = 0;
        if (now - lastTick < Controller::TICK_MS)
            return;
        lastTick = now;
        std::optional<uint32_t> dayTimeSeconds; // empty: clock not valid
        time_t utc = 0;
        if (Clock::getUtc(utc))
            dayTimeSeconds = utc % SECONDS_PER_DAY;
        Controller::update(now, dayTimeSeconds);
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

    if (!SensorManager::init())
        Logger::log(Logger::ErrorLevel::WARN, "not all sensors initialised, see log");
    ApDeviceRegistry::init();

#ifdef ONE_TIME_SETUP
    OneTimeSetup::run();
#endif
#ifdef HW_TEST_SEQUENCE
    HardwareTest::prepareRelay();
#endif

    Controller::init(); // loads the schedules of all relays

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
    HardwareTest::run(now); // sets the mode, the controller turns it into desiredOn
#endif
    runController(now);
    // StatusLog::logDevices(now);
    StatusLog::logSensors(now);
    vTaskDelay(pdMS_TO_TICKS(10)); // give the CPU back between rounds
}
