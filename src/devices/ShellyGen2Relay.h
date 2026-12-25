#pragma once

#include "devices/ApDeviceRelayBase.h"
#include "devices/EntityType.h"
#include "Arduino.h"
#include "ArduinoJson.h"


/**
 * @brief Switch output of every Shelly with the Gen2/Gen3 RPC API (Plug S, Power Strip, ...).
 *        Failsafe: "toggle_after" of Switch.Set.
 */
class ShellyGen2Relay : public ApDeviceRelayBase
{
public:
    ~ShellyGen2Relay() = default;
    static ShellyGen2Relay *recover(const char *nvsNamespace, uint8_t idx, EntityType type);
    static ShellyGen2Relay *onboard(const char *nvsNamespace, uint8_t idx, EntityType type, JsonObjectConst data);
    bool buildSwitchRequest(bool on, char *buffer, size_t len) const override;
    bool applyResponse(JsonObjectConst data) override;

private:
    ShellyGen2Relay(const char *nvsNamespace, uint8_t idx, EntityType type);
};
