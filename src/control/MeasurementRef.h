#pragma once

#include <cstdint>

/**
 * @brief Tells where a measurement comes from, without holding the value.
 * @note Stored in the NVS byte by byte: never change the order or the types.
 */
struct MeasurementRef
{
    enum class Source : uint8_t
    {
        NONE =0, ///< no sensor
        LOCAL = 1,///< wired sensor of the MainUnit
        REMOTE =2///< measurement entity of an ApDevice
    };
    Source source = Source::NONE;
    uint8_t localSensorId = UINT8_MAX; ///< sensor id at the MainUnit (HardwareVariant.h)
    uint8_t remoteDeviceId = UINT8_MAX; ///< device id in the ApDeviceRegistry
    uint8_t remoteEntityIdx = UINT8_MAX; ///< entity position of the measurement at that device
};
