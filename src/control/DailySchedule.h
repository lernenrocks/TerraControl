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

class DailySchedule
{
public:
    enum class DecisionResult : uint8_t
    {
        // no decision, the failsafe runs out:
        NO_ENTRY,      // list is empty
        NO_HYSTERESIS, // not set yet, the user has to choose one
        NO_VALUE,      // measurement invalid or too old
        // decision:
        POWER_ON,
        POWER_OFF
    };
    DailySchedule(uint8_t deviceId, uint8_t entityIdx);
    bool load();
    bool clear();

    // std::optional instead of bool + reference: missing measurement is a regular case
    //(sensor failed or value too old)
    DecisionResult decide(uint32_t seconds, std::optional<float> value, bool desiredOn) const;

    bool setNewSchedule(EntryList &entries);
    bool setHysteresis(float hysteresis);
    bool setActiveAbove(bool activeAbove);

    float getHysteresis() const;
    bool getActiveAbove() const;

    bool setName(const char *name);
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