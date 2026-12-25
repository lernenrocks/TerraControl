#pragma once

/**
 * @brief Console output until the web GUI shows the same. Each function has its own timer and is
 *        called from loop(): comment the call out to silence it.
 */
namespace StatusLog
{
    void logSensors(unsigned long now); ///< local sensors
    void logDevices(unsigned long now); ///< devices at the Soft-AP with their relays and measurements
}
