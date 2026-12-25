#pragma once

#include <optional>
#include <cstdint>

#include "devices/ApDeviceRegistry.h"

/**
 * @brief Decides for every relay whether it should be on or off.
 *
 * Runs in the loop task (core 1). Only writes the wish (desiredOn) and the time of the decision
 * (lastDecision) to the relay - the NetworkWorker does the switching. Without a valid decision
 * lastDecision gets old, the failsafe is no longer renewed and the relay drops by itself.
 *
 * Owns one DailySchedule per relay. The list is protected by the ApDeviceRegistry::Lock.
 */
namespace Controller
{
    /**
     * @brief How often update() is called (from loop()). Must stay well below DECISION_MAX_AGE_MS
     * (ApDeviceRelayBase.h): every tick renews lastDecision, a missed tick must not age it out.
     */
    constexpr unsigned long TICK_MS = 1000;

    /**
     * @brief Creates and loads the schedule of every relay. Boot only, after ApDeviceRegistry::init().
     *        Takes the registry lock itself.
     */
    void init();
    /**
     * @brief The only way to remove a device: deletes the schedules of its relays, clears references
     *        of other schedules to its measurements and finally removes the device itself.
     * @param lock proves that the caller holds the registry lock
     * @return false if a write failed: the device stays, the call can be repeated
     */
    bool removeDevice(const ApDeviceRegistry::Lock &lock, uint8_t deviceId);
    /**
     * @brief One controller tick: decides for every relay. Takes the registry lock itself.
     * @param now current millis()
     * @param dayTimeSeconds second of the day in UTC, empty while the clock is not valid - then only
     *        relays in AUTO get no decision, manual switching still works
     */
    void update(unsigned long now, std::optional<uint32_t>dayTimeSeconds);
}
