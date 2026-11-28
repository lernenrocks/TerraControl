#include "sensors/SensorManager.h"
#include "sensors/DHT22Temperature.h"
#include "sensors/DHT22Humidity.h"
#include "sensors/SoilMoisture.h"
#include "system/Logger.h"
#include <vector>

constexpr const uint8_t MAX_DHT_22 = 4;

namespace
{
    std::vector<SensorBase *> sensors;
    DHT dht[MAX_DHT_22] = {DHT(DHTPIN_0, DHT22), DHT(DHTPIN_1, DHT22), DHT(DHTPIN_2, DHT22), DHT(DHTPIN_3, DHT22)};
    uint8_t nextSensorId = 0;
    SensorBase *find(const uint8_t sensorId)
    {
        for (SensorBase *s : sensors)
        {
            if (s->getSensorId() == sensorId)
            {
                return s;
            }
        }
        return nullptr;
    }
}
namespace SensorManager
{
    bool init()
    {
        bool success=true;
        // initialise DHT
        for (size_t i = 0; i < MAX_DHT_22; i++)
        {
            dht[i].begin();
            DHT22Temperature *dhtT = new (std::nothrow) DHT22Temperature(&dht[i], nextSensorId);
            if (!dhtT)
            {
                char msg[64];
                snprintf(msg, sizeof(msg), "DHT allocation failed, pin index %d, free heap %u", (int)i, ESP.getFreeHeap());
                Logger::log(Logger::ErrorLevel::ERROR, msg);
                success = false;
            }
            else
            {
                sensors.push_back(dhtT);
            }
            nextSensorId++;
            DHT22Humidity *dhtH = new (std::nothrow) DHT22Humidity(&dht[i], nextSensorId);
            if (!dhtH)
            {
                char msg[64];
                snprintf(msg, sizeof(msg), "DHT allocation failed, pin index %d, free heap %u", (int)i, ESP.getFreeHeap());
                Logger::log(Logger::ErrorLevel::ERROR, msg);
                success = false;
            }
            else
            {
                sensors.push_back(dhtH);
            }
            nextSensorId++;
        }
        SoilMoisture *soilM = new (std::nothrow) SoilMoisture(ANALOG_IN_0, nextSensorId);
        if (!soilM)
        {
            char msg[64];
            snprintf(msg, sizeof(msg), "Soil Moisture Sensor allocation failed, pin %d, free heap %u", ANALOG_IN_0, ESP.getFreeHeap());
            Logger::log(Logger::ErrorLevel::ERROR, msg);
            success = false;
        }
        else
        {
            sensors.push_back(soilM);
            
        }
        nextSensorId++;
        return success;
    }
    bool readSensor(float &value, bool raw, uint8_t sensorId,unsigned long now)
    {
        SensorBase *s = find(sensorId);
        if (!s)
            return false;
        return s->read(value, raw, now);
    }

    bool getSensorCalibrationJson(char *buffer, size_t len, uint8_t sensorId)
    {
        SensorBase *s = find(sensorId);
        if (!s)
            return false;
        return s->getCalibrationJson(buffer, len);
    }

    bool getSensorCalibrationValuesJson(char *buffer, size_t len, uint8_t sensorId)
    {
        SensorBase *s = find(sensorId);
        if (!s)
            return false;
        return s->getCalibrationValuesJson(buffer, len);
    }
    bool calibrateSensorHardware(JsonObjectConst data, uint8_t sensorId)
    {
        SensorBase *s = find(sensorId);
        if (!s)
            return false;
        return s->calibrateSensorHardware(data);
    }
    bool getSensorConfigJson(char *buffer, size_t len, uint8_t sensorId)
    {
        SensorBase *s = find(sensorId);
        if (!s)
            return false;
        const char *type = s->getType();
        const char *name = s->getName();
        const char *unit = s->getUnit();
        int precision = s->getPrecision();
        float scale = s->getScale();
        float offset = s->getOffset();

        StaticJsonDocument<256> doc;
        doc[CONFIG_KEY_SENSOR_ID] = sensorId;
        doc[CONFIG_KEY_SENSOR_TYPE] = type;
        doc[CONFIG_KEY_SENSOR_NAME] = name;
        doc[CONFIG_KEY_SCALE] = scale;
        doc[CONFIG_KEY_OFFSET] = offset;
        doc[CONFIG_KEY_PRECISION] = precision;
        doc[CONFIG_KEY_UNIT] = unit;

        if (measureJson(doc) >= len)
        {
            Logger::log(Logger::ErrorLevel::ERROR, "Sensor config json buffer to small");
            return false;
        }
        serializeJson(doc, buffer, len);
        return true;
    }
    bool calibrateSensorConfig(JsonObjectConst data, uint8_t sensorId)
    {
        SensorBase *s = find(sensorId);
        if (!s)
            return false;
        bool success = true;
        if (!data[CONFIG_KEY_SENSOR_NAME].isNull())
        {
            const char *newName = data[CONFIG_KEY_SENSOR_NAME];
            if (!s->setName(newName))
            {
                char msg[64] = {};
                snprintf(msg, sizeof(msg), "sensor %d could not set name", sensorId);
                Logger::log(Logger::ErrorLevel::WARN, msg);
                success = false;
            }
        }
        if (!data[CONFIG_KEY_UNIT].isNull())
        {
            const char *newUnit = data[CONFIG_KEY_UNIT];
            if (!s->setUnit(newUnit))
            {
                char msg[64] = {};
                snprintf(msg, sizeof(msg), "sensor %d could not set unit", sensorId);
                Logger::log(Logger::ErrorLevel::WARN, msg);
                success = false;
            }
        }
        if (!data[CONFIG_KEY_SCALE].isNull())
        {
            float newScale = data[CONFIG_KEY_SCALE];
            if (!s->setScale(newScale))
            {
                char msg[64] = {};
                snprintf(msg, sizeof(msg), "sensor %d could not set scale", sensorId);
                Logger::log(Logger::ErrorLevel::WARN, msg);
                success = false;
            }
        }
        if (!data[CONFIG_KEY_OFFSET].isNull())
        {
            float newOffset = data[CONFIG_KEY_OFFSET];
            if (!s->setOffset(newOffset))
            {
                char msg[64] = {};
                snprintf(msg, sizeof(msg), "sensor %d could not set offset", sensorId);
                Logger::log(Logger::ErrorLevel::WARN, msg);
                success = false;
            }
        }
        if (!data[CONFIG_KEY_PRECISION].isNull())
        {
            int newPrecision = data[CONFIG_KEY_PRECISION];
            if (!s->setPrecision(newPrecision))
            {
                char msg[64] = {};
                snprintf(msg, sizeof(msg), "sensor %d could not set precision", sensorId);
                Logger::log(Logger::ErrorLevel::WARN, msg);
                success = false;
            }
        }
        return success;
    }
    void resetSensor(uint8_t sensorId)
    {
        SensorBase *s = find(sensorId);
        if (!s)
            return;
        s->reset();
    }

    void printSensorsToSerial(unsigned long now)
    {
        for (SensorBase *s : sensors)
        {
            const char *name = s->getName();

            float value;
            if (s->read(value, false, now))
            {
                const char *unit = s->getUnit();
                Serial.printf("[%d] %s (%s): %.2f %s\n", s->getSensorId(), name, s->getType(), value, unit);
            }
            else
            {
                Serial.printf("[%d] %s (%s): invalid\n", s->getSensorId(), name, s->getType());
            }
        }
    }

    void printSensorConfigsToSerial()
    {
        for (SensorBase *s : sensors)
        {
            char buffer[256];
            if (getSensorConfigJson(buffer, sizeof(buffer), s->getSensorId()))
            {
                Serial.println(buffer);
            }
        }
    }
}
