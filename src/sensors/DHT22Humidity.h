#pragma once

#include "sensors/SensorBase.h"
#include <DHT.h>

/**
 * @brief Humidity of a DHT22. Shares the DHT object with the DHT22Temperature at the same pin.
 *
 * Exactly 0.0 counts as invalid: a DHT22 without supply runs parasitically over the data line and
 * sends only zeros with a valid checksum.
 */
class DHT22Humidity : public SensorBase
{
public:
    DHT22Humidity(DHT *dht, uint8_t sensorId);
    ~DHT22Humidity()=default;
    bool getCalibrationJson(char *buffer, size_t len) override;
    bool getCalibrationValuesJson(char *buffer, size_t len) override;
    bool calibrateSensorHardware(JsonObjectConst data) override;
    void reset() override;
    const char *getDefaultUnit() const override;
    int getDefaultPrecision() const override;

private:
    DHT *dht;
    unsigned long lastReadTime = 0;
    float lastValue = NAN;
    static constexpr const char *defaultUnit = "%";
    static constexpr int defaultPrecision = 1;

    bool readRaw(float &buffer) override;
};
