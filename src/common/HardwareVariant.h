#pragma once
#include <cstdint>
#include "sensors/SensorTypes.h"

/**
 * @brief One local measurement of the hardware variant: which sensor is wired to which pin.
 * @note Never use an assigned sensorId for something else within a variant: the NVS keys
 *       ("s<id>_...") and the schedules refer to it.
 */
struct SensorDefinition
{
    uint8_t sensorId;
    SensorType sensorType;
    uint8_t pin;
};

#if defined(VARIANT_DHT22X4_SOILX1)

/**
 * @brief Readable name of the variant, selected at build time with -D VARIANT_... (platformio.ini).
 *
 * The sensors are part of the firmware, not of the NVS: the MainUnit knows them even after a
 * factory reset. Two rows with the same pin share one DHT22.
 */
inline constexpr char VARIANT_NAME[]="DHT22x4_SOILx1";
inline constexpr SensorDefinition SENSORS[] = {
    {0, SensorType::DHT22_TEMPERATURE, 33},
    {1, SensorType::DHT22_HUMIDITY,    33},
    {2, SensorType::DHT22_TEMPERATURE, 25},
    {3, SensorType::DHT22_HUMIDITY,    25},
    {4, SensorType::DHT22_TEMPERATURE, 26},
    {5, SensorType::DHT22_HUMIDITY,    26},
    {6, SensorType::DHT22_TEMPERATURE, 27},
    {7, SensorType::DHT22_HUMIDITY,    27},    
    {8, SensorType::SOIL_MOISTURE,     35},
};

#else
#error "no hardware variant set. (-D VARIANT_... in platformio.ini)"
#endif

/** @brief One step of the FNV-1a hash. */
constexpr void mixByte(uint32_t &hash, uint8_t byte)
{
    constexpr uint32_t prime = 16777619u;
    (hash^=byte)*=prime;
}

/**
 * @brief Checksum over the sensor table, computed by the compiler. Shown in the boot log next to
 *        VARIANT_NAME; meant for refusing a firmware built for other hardware (OTA, not built yet).
 */
constexpr uint32_t computeChecksum()
{
    uint32_t hash = 2166136261u;
    
    for (const SensorDefinition &sensor : SENSORS)
    {
        mixByte(hash, sensor.sensorId);
        mixByte(hash, static_cast<uint8_t>(sensor.sensorType));
        mixByte(hash,sensor.pin);
    }
    return hash;
}

inline constexpr uint32_t VARIANT_CHECKSUM = computeChecksum();
//static_assert(VARIANT_CHECKSUM!=0);//check error - needed once

