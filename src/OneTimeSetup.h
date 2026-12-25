#pragma once

/**
 * @brief Writes settings into the NVS that have no user interface yet, compiled in with
 *        -D ONE_TIME_SETUP (platformio.ini): flash once with it, then once without. Needed again
 *        after every "pio run -t erase".
 */
namespace OneTimeSetup
{
    void run(); ///< after the init() of System, SensorManager and ApDeviceRegistry
}
