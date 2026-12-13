#include <cinttypes> // PRIu32/PRIx32: printf format for uint32_t (long on the new toolchain)
#include "sensors/SensorManager.h"
#include "sensors/DHT22Temperature.h"
#include "sensors/DHT22Humidity.h"
#include "sensors/SoilMoisture.h"
#include "common/Logger.h"
#include "common/HardwareVariant.h"
#include <iterator>
#include <new>

namespace
{
    constexpr size_t SENSOR_COUNT = std::size(SENSORS);
    SensorBase *sensors[SENSOR_COUNT];
    DHT *dhts[SENSOR_COUNT];

    DHT *getDht(size_t idx)
    {
        for (size_t i = 0; i < idx; i++)
        {
            if (dhts[i] && SENSORS[i].pin == SENSORS[idx].pin)
                return dhts[i];
        }
        DHT *dht = new (std::nothrow) DHT(SENSORS[idx].pin, DHT22);
        if (dht)
            dht->begin();
        return dht;
    }

    SensorBase *find(const uint8_t sensorId)
    {
        for (SensorBase *s : sensors)
        {
            if (s && s->getSensorId() == sensorId)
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
        bool success = true;
        for (size_t i = 0; i < SENSOR_COUNT; i++)
        {
            const SensorDefinition &def = SENSORS[i];
            switch (def.sensorType)
            {
            case SensorType::DHT22_TEMPERATURE:
                dhts[i] = getDht(i);
                if (dhts[i])
                    sensors[i] = new (std::nothrow) DHT22Temperature(dhts[i], def.sensorId);
                break;
            case SensorType::DHT22_HUMIDITY:
                dhts[i] = getDht(i);
                if (dhts[i])
                    sensors[i] = new (std::nothrow) DHT22Humidity(dhts[i], def.sensorId);
                break;
            case SensorType::SOIL_MOISTURE:
                sensors[i] = new (std::nothrow) SoilMoisture(def.pin, def.sensorId);
                break;
            default:
                break;
            }
            if (!sensors[i])
            {
                char msg[80];
                snprintf(msg, sizeof(msg), "Sensor %u (pin %u) not created, free heap %" PRIu32,
                         def.sensorId, def.pin, ESP.getFreeHeap());
                Logger::log(Logger::ErrorLevel::ERROR, msg);
                success = false;
            }
        }
        return success;
    }
    bool readSensor(float &value, bool raw, uint8_t sensorId, unsigned long now)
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
}
