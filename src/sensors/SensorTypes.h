#pragma once

/**
 * @brief type of Sensor
 */
enum class SensorType{
    DHT22_TEMPERATURE, /** <@brief Temperature from DHT22 Sensor */
    DHT22_HUMIDITY, /** <@brief Humidity from DHT22 Sensor */
    SOIL_MOISTURE, /** <@brief capacitive Soil Moisture Sensor */
    UNKNOWN /** <@brief default value, not implemented Sensor */
};