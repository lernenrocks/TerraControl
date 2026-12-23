#pragma once

#include <cstdint>

//Tells where a measurement comes from, does not contain the
//value, Stored in NVS as it is
// @note never change the order
struct MeasurementRef
{
    enum class Source : uint8_t
    {
        NONE =0, //no sensor
        LOCAL = 1,//wired sensor
        REMOTE =2// measurement of an ApDeviceEntity
    };
    Source source = Source::NONE;
    uint8_t localSensorId = UINT8_MAX; //sensor id at MainUnit
    uint8_t remoteDeviceId = UINT8_MAX; //remote Device
    uint8_t remoteEntityIdx = UINT8_MAX; // position of the measurement on remote Device
};
