#pragma once

#include <optional>
#include <cstdint>

#include "devices/ApDeviceRegistry.h"

namespace Controller
{
    // How often update() is called (from loop()). Must stay well below DECISION_MAX_AGE_MS
    // (ApDeviceRelayBase.h): every tick renews lastDecision, a missed tick must not age it out.
    constexpr unsigned long TICK_MS = 1000;

    void init();
    bool removeDevice(const ApDeviceRegistry::Lock &lock, uint8_t deviceId);
    void update(unsigned long now, std::optional<uint32_t>dayTimeSeconds);
}
