#pragma once

#include <cstdint>
#include <optional>

#include "control/EntryList.h"
#include "storage/NvsStorage.h"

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

private:
    char _nvsNamespace[NvsStorage::NVS_KEY_LEN] = {};
    EntryList _entries;
    float _hysteresis = 0;
    bool _activeAbove = false;
};