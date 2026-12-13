#pragma once
#include <cstdint>
#include "sensors/SensorTypes.h"

struct SensorDefinition
{
    uint8_t sensorId;
    SensorType sensorType;
    uint8_t pin;
};

#if defined(VARIANT_DHT22X4_SOILX1)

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

constexpr void mixByte(uint32_t &hash, uint8_t byte)
{
    constexpr uint32_t prime = 16777619u;
    (hash^=byte)*=prime;
}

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

