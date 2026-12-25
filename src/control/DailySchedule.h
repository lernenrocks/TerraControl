#pragma once

#include <cstdint>
#include <optional>

#include "control/EntryList.h"
#include "storage/NvsStorage.h"
#include "control/MeasurementRef.h"

constexpr char CONFIG_KEY_SCHEDULE_NAME[] = "name";
constexpr char CONFIG_KEY_SCHEDULE_MEASUREMENT[] = "measurement";
constexpr size_t SCHEDULE_NAME_LEN = 32;

constexpr char CONFIG_KEY_SCHEDULE_ENTRIES[] = "entries";
constexpr char CONFIG_KEY_SCHEDULE_HYSTERESIS[] = "hysteresis";
constexpr char CONFIG_KEY_SCHEDULE_ACTIVE_ABOVE[] = "activeAbove";

/**
 * @brief Switching rule of one relay for 24 hours: a list of entries plus the measurement they use.
 *
 * Belongs to exactly one relay (device id + entity position, fixed at construction). The relay
 * and the sensor know nothing about it. Stored in its own NVS namespace
 * "sched_<deviceId>_<entity>"; setters write the NVS first and the RAM only on success.
 *
 * Owned by the Controller, protected by the ApDeviceRegistry::Lock.
 * Threshold, hysteresis and measurement are in the displayed (scaled) unit.
 */
class DailySchedule
{
public:
    /** @brief Decision, or the reason why there is none. */
    enum class DecisionResult : uint8_t
    {
        // no decision, the failsafe runs out:
        NO_ENTRY,      ///< list is empty
        NO_HYSTERESIS, ///< not set yet, the user has to choose one
        NO_VALUE,      ///< measurement invalid or too old
        // decision:
        POWER_ON,
        POWER_OFF
    };
    DailySchedule(uint8_t deviceId, uint8_t entityIdx);
    /**
     * @brief Loads the schedule from the NVS. Nothing stored is fine: the list stays empty.
     * @return false if the stored entries are damaged: the list stays empty, the NVS is not touched
     */
    bool load();
    /** @brief Deletes the stored schedule and resets everything to its initial values. */
    bool clear();

    /**
     * @brief Decides for a second of the day. Pure calculation, does not log (runs every second).
     *
     * ON_DEMAND switches at threshold and threshold - hysteresis; in between the state is kept.
     * @param seconds second of the day in UTC
     * @param value measurement. std::optional instead of bool + reference: a missing measurement is
     *        a regular case (sensor failed or device offline)
     * @param desiredOn wish so far, not actualOn: that one lags behind
     */
    DecisionResult decide(uint32_t seconds, std::optional<float> value, bool desiredOn) const;

    /**
     * @brief Replaces all entries at once.
     * @param entries new list; holds the previous entries afterwards if the call succeeded
     * @return false if storing failed: the running schedule stays as it is
     */
    bool setNewSchedule(EntryList &entries);
    /** @brief Rejects values <= 0: 0 means "not set yet", ON_DEMAND decides nothing then. */
    bool setHysteresis(float hysteresis);
    /** @brief true: on above the threshold (fan). false: on below it (heating, irrigation). */
    bool setActiveAbove(bool activeAbove);

    float getHysteresis() const;
    bool getActiveAbove() const;

    bool setName(const char *name);
    /** @brief Does not check whether the sensor exists; without it decide() returns NO_VALUE. */
    bool setMeasurement(const MeasurementRef &measurement);

    const char *getName() const;
    MeasurementRef getMeasurement() const;
    uint8_t getRelayDeviceId() const;
    uint8_t getRelayEntityIdx() const;

private:
    char _nvsNamespace[NvsStorage::NVS_KEY_LEN] = {};
    EntryList _entries;
    float _hysteresis = 0;
    bool _activeAbove = false;
    char _name[SCHEDULE_NAME_LEN] = {};
    MeasurementRef _measurement;
    const uint8_t _relayDeviceId;
    const uint8_t _relayEntityIdx;
};