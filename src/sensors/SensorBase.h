#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "storage/NvsStorage.h"
#include "common/SensorConfigKeys.h"
#include <atomic>

/** @brief Only for local sensors - ApDeviceSensor gets index and type from EntityBase. */
constexpr const char CONFIG_KEY_SENSOR_TYPE[] = "type";
constexpr const char CONFIG_KEY_SENSOR_ID[] = "id";
/**
 * @brief NVS layout: all local sensors share one namespace, every key prefixed with the sensor id
 * ("s<id>_<key>", e.g. "s3_scale") - the number of namespaces does not grow with the sensors.
 */
constexpr const char SENSOR_NVS_NAMESPACE[] = "sensors";

/**
 * @brief Base class for all wired sensors: name, scale, offset, precision and unit.
 *
 * A concrete class implements readRaw() and has to recognise the failure patterns of its sensor
 * there - some fail with a plausible value. An invalid value must never be reported as valid,
 * switching decisions depend on it.
 * Settings are mirrored in RAM; setters write the NVS first and the RAM only on success.
 */
class SensorBase
{
public:
    SensorBase(uint8_t sensorId, const char *type, int defaultPrecision, const char *defaultUnit);
    virtual ~SensorBase() = default;

    /**
     * @brief Reads the sensor and applies scale and offset.
     * @param raw true: without scale and offset
     * @return false if the reading is invalid
     */
    bool read(float &value, bool raw, unsigned long now);

    virtual bool getCalibrationJson(char *buffer, size_t len) = 0;
    virtual bool getCalibrationValuesJson(char *buffer, size_t len) = 0;
    virtual bool calibrateSensorHardware(JsonObjectConst data) = 0;
    virtual void reset() = 0;
    virtual const char *getDefaultUnit() const = 0;
    virtual int getDefaultPrecision() const = 0;
    const char *getName() const;
    bool setName(const char *name);
    float getScale() const;
    bool setScale(float scale);
    float getOffset() const;
    bool setOffset(float offset);
    int getPrecision() const;
    bool setPrecision(int precision);
    const char *getUnit() const;
    bool setUnit(const char *unit);

    const char *getType() const;
    uint8_t getSensorId() const;

    /** @brief Time (millis()) of the last valid reading, 0: none since boot. */
    unsigned long getLastValid() const;

protected:
    /**
     * @brief Builds this sensor's prefixed key ("s<id>_<key>") into a buffer of NvsStorage::NVS_KEY_LEN.
     * Cannot fail: every key name is checked by a static_assert (SensorConfigKeys.h).
     */
    void nvsKey(const char *key, char *buffer, size_t len) const;

private:
    uint8_t _sensorId;
    const char *_type;
    char _name[SENSOR_NAME_LEN] = {};
    float _scale = DEFAULT_SCALE;
    float _offset = DEFAULT_OFFSET;
    int _precision = 0;
    char _unit[SENSOR_UNIT_LEN] = {};
    std::atomic<unsigned long> _lastValid=0ul;
    /** @brief Reads the unscaled value. false if it is invalid. */
    virtual bool readRaw(float &buffer) = 0;
    /** @brief Loads the settings and stores the default for every missing one. */
    void ensureDefaults(int defaultPrecision, const char *defaultUnit);

};
