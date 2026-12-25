#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

/**
 * @brief Creates the wired sensors of the hardware variant and reads them on request.
 *
 * Runs in the loop task (core 1). Not protected against access from another task yet - needed as
 * soon as the ApiWorker changes settings. Measurements of devices at the Soft-AP do not come through
 * here, see ApDevice::readSensor().
 */
namespace SensorManager
{
    /**
     * @brief Creates all sensors of the variant. A sensor that is not connected is created as well and
     *        delivers invalid values.
     * @return false if at least one could not be created
     */
    bool init();

    /**
     * @brief Measures now (or uses the last reading if the sensor's minimum interval is not over).
     * @param raw true: without scale and offset
     * @param now current millis()
     * @return false for an unknown id or an invalid value; value may then hold the faulty reading
     */
    bool readSensor(float &value, bool raw, uint8_t sensorId, unsigned long now);

    /** @brief Steps of the hardware calibration for the GUI: a list of instructions and keys. */
    bool getSensorCalibrationJson(char *buffer, size_t len, uint8_t sensorId);
    /** @brief Stored calibration values. */
    bool getSensorCalibrationValuesJson(char *buffer, size_t len, uint8_t sensorId);
    /** @brief Stores the values measured in the calibration steps. */
    bool calibrateSensorHardware(JsonObjectConst data, uint8_t sensorId);
    /** @brief Name, unit, scale, offset and precision of a sensor. */
    bool getSensorConfigJson(char *buffer, size_t len, uint8_t sensorId);
    /** @brief Sets the fields present in data. false if at least one was rejected, the others are set. */
    bool calibrateSensorConfig(JsonObjectConst data, uint8_t sensorId);
    /** @brief Scale, offset, precision and unit back to their defaults; name and calibration stay. */
    void resetSensor(uint8_t sensorId);

}
