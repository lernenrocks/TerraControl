#pragma once
// Stands in for the local sensors in native tests: the real SensorManager needs the hardware.
// A sensor without a value answers like a failed one (readSensor() returns false).
#include <cstdint>
#include <map>

namespace FakeSensors
{
    inline std::map<uint8_t, float> values; // sensorId -> value
}
