#include "devices/ShellyGen2Relay.h"
#include "devices/ApDevice.h"
#include <new>

ShellyGen2Relay *ShellyGen2Relay::recover(const char *nvsNamespace, uint8_t idx, EntityType type)
{
    ShellyGen2Relay *relay = new (std::nothrow) ShellyGen2Relay(nvsNamespace, idx, type);
    if (!relay)
        return nullptr;
    if (!relay->load())
    {
        delete relay;
        return nullptr;
    }
    return relay;
}

ShellyGen2Relay *ShellyGen2Relay::onboard(const char *nvsNamespace, uint8_t idx, EntityType type, JsonObjectConst data)
{
        ShellyGen2Relay *relay = new (std::nothrow) ShellyGen2Relay(nvsNamespace, idx, type);
    if (!relay)
        return nullptr;
    if (!relay->write(data))
    {
        delete relay;
        return nullptr;
    }
    return relay;
}


bool ShellyGen2Relay::buildSwitchRequest(bool on, char *buffer, size_t len) const
{
    if (len < REQUEST_URI_LEN)
        return false;
    if (on)
    {
        snprintf(buffer, len, "rpc/Switch.Set?id=%u&on=true&toggle_after=%d",
                 ApDeviceRelayBase::getOutputIdx(), getFailsafeSeconds());
    }
    else
    {
        snprintf(buffer, len, "rpc/Switch.Set?id=%u&on=false",
                 ApDeviceRelayBase::getOutputIdx());
    }

    return true;
}

bool ShellyGen2Relay::applyResponse(JsonObjectConst data)
{
    char key[16] = {};
    snprintf(key, sizeof(key), "switch:%u", getOutputIdx());
    JsonVariantConst mine = data[key];
    JsonVariantConst output = mine["output"];
    if (mine.isNull())
        return false; // no such output in the response, never guess a state
    if(!output.is<bool>())
        return false;
     markSwitchState(output.as<bool>());
    return true;
}

// private
ShellyGen2Relay::ShellyGen2Relay(const char *nvsNamespace, uint8_t idx, EntityType type)
    : ApDeviceRelayBase(nvsNamespace, idx, type) {}
