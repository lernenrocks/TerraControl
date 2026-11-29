#pragma once

namespace Controller
{
    // How often update() is called (from loop()). Must stay well below DECISION_MAX_AGE_MS
    // (ApDeviceRelayBase.h): every tick renews lastDecision, a missed tick must not age it out.
    constexpr unsigned long TICK_MS = 1000;

    void update(unsigned long now);

    // PROOF OF CONCEPT (hardware test): temperature of the DHT22 for the hardcoded rule in the
    // AUTO case, handed in by loop() before update() - keeps the controller free of the
    // SensorManager (native tests). Replaced by real switching rules.
    void setPocTemperature(float value, bool valid);
}
