#ifdef ONE_TIME_SETUP
#include "OneTimeSetup.h"

#include <ArduinoJson.h>

#include "common/Logger.h"
#include "control/DailySchedule.h"
#include "devices/ApDeviceRegistry.h"
#include "devices/ApDeviceRelayBase.h"
#include "sensors/SensorManager.h"
#include "sensors/SoilMoisture.h"
#include "system/System.h"
#include "wifi_config.h" // gitignored: WIFI_SSID, WIFI_PW

namespace
{
    void storeStaCredentials()
    {
        const bool stored = System::setStaSsid(WIFI_SSID) && System::setStaPassword(WIFI_PW) && System::setStaMode(true);
        Logger::log(stored ? Logger::ErrorLevel::MESSAGE : Logger::ErrorLevel::ERROR,
                    stored ? "STA credentials stored" : "STA credentials NOT stored");
    }

    void storeSoilCalibration() // sensorId 8
    {
        StaticJsonDocument<64> calibration;
        calibration[CALIBRATE_KEY_DRY] = 3080.0f;
        calibration[CALIBRATE_KEY_WET] = 1220.0f;
        const bool stored = SensorManager::calibrateSensorHardware(calibration.as<JsonObjectConst>(), 8);
        Logger::log(stored ? Logger::ErrorLevel::MESSAGE : Logger::ErrorLevel::ERROR,
                    stored ? "soil moisture calibration stored" : "soil moisture calibration NOT stored");
    }

    // Heating on demand, all day: on below 28 degrees, off from 30. Sensor 6 = temperature of
    // the DHT22 at GPIO 27 (common/HardwareVariant.h).
    void storeTestSchedule() // relay 0 of device 0
    {
        MeasurementRef temperature;
        temperature.source = MeasurementRef::Source::LOCAL;
        temperature.localSensorId = 6;
        EntryList entries;
        DailySchedule schedule(0, 0);
        const bool stored = entries.fromCsv("v1\n0,D,30\n") && schedule.setNewSchedule(entries) &&
                            schedule.setHysteresis(2) && schedule.setActiveAbove(false) &&
                            schedule.setMeasurement(temperature) && schedule.setName("Test heating");
        Logger::log(stored ? Logger::ErrorLevel::MESSAGE : Logger::ErrorLevel::ERROR,
                    stored ? "test schedule stored" : "test schedule NOT stored");
    }

    // Longer than a restart of the MainUnit (about 35 s): the relay has to stay on meanwhile.
    void storeTestFailsafe() // relay 0 of device 0
    {
        ApDeviceRegistry::Lock lock;
        ApDevice *device = ApDeviceRegistry::find(lock, static_cast<uint8_t>(0));
        EntityBase *entity = device ? device->getEntity(0) : nullptr;
        ApDeviceRelayBase *relay = entity ? entity->as<ApDeviceRelayBase>() : nullptr;
        const bool stored = relay && relay->setFailsafeSeconds(120);
        Logger::log(stored ? Logger::ErrorLevel::MESSAGE : Logger::ErrorLevel::ERROR,
                    stored ? "test failsafe stored" : "test failsafe NOT stored");
    }
}

namespace OneTimeSetup
{
    void run()
    {
        storeStaCredentials();
        storeSoilCalibration();
        storeTestSchedule();
        storeTestFailsafe();
    }
}
#endif // ONE_TIME_SETUP
