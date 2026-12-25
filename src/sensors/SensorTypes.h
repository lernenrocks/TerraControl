#pragma once

/**
 * @brief Kind of a local measurement, used in the table of the hardware variant.
 * @note Append new types at the end: the value is part of VARIANT_CHECKSUM.
 */
enum class SensorType{
    DHT22_TEMPERATURE, /**< Temperature from DHT22 Sensor */
    DHT22_HUMIDITY, /**< Humidity from DHT22 Sensor */
    SOIL_MOISTURE, /**< capacitive Soil Moisture Sensor */
    UNKNOWN /**< default value, not implemented Sensor */
};