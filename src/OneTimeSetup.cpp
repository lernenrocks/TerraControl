#ifdef ONE_TIME_SETUP
#include "OneTimeSetup.h"

#include <ArduinoJson.h>

#include "common/Logger.h"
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
}

namespace OneTimeSetup
{
    void run()
    {
        storeStaCredentials();
        storeSoilCalibration();
    }
}
#endif // ONE_TIME_SETUP
