#include "FakeSensorManager.h"
#include "sensors/SensorManager.h"

bool SensorManager::readSensor(float &value, bool, uint8_t sensorId, unsigned long)
{
    auto it = FakeSensors::values.find(sensorId);
    if (it == FakeSensors::values.end())
        return false;
    value = it->second;
    return true;
}
