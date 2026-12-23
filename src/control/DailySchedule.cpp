#include <cmath>
#include <cstdio>
#include <cstring>
#include "control/DailySchedule.h"
#include "common/Logger.h"

namespace
{
    bool isValidHysteresis(float value)
    {
        return std::isfinite(value) && value > 0;
    }
}
DailySchedule::DailySchedule(uint8_t deviceId, uint8_t entityIdx) : _relayDeviceId(deviceId), _relayEntityIdx(entityIdx)
{
    snprintf(_nvsNamespace, sizeof(_nvsNamespace), "sched_%u_%u", deviceId, entityIdx);
}

bool DailySchedule::load()
{
    char csv[SCHEDULE_CSV_MAX] = {};
    {
        NvsStorage::Session session(_nvsNamespace, true);
        float hysteresis = 0;
        if (NvsStorage::readFloat(CONFIG_KEY_SCHEDULE_HYSTERESIS, hysteresis) && isValidHysteresis(hysteresis))
            _hysteresis = hysteresis;
        NvsStorage::readBool(CONFIG_KEY_SCHEDULE_ACTIVE_ABOVE, _activeAbove);
        NvsStorage::readString(CONFIG_KEY_SCHEDULE_NAME, _name, sizeof(_name));
        NvsStorage::readBytes(CONFIG_KEY_SCHEDULE_MEASUREMENT, &_measurement, sizeof(_measurement));
        if (!NvsStorage::hasKey(CONFIG_KEY_SCHEDULE_ENTRIES))
            return true; // empty list
        NvsStorage::readString(CONFIG_KEY_SCHEDULE_ENTRIES, csv, sizeof(csv));
    }
    EntryList loadedList;
    if (!loadedList.fromCsv(csv))
    {
        char msg[64] = {};
        snprintf(msg, sizeof(msg), "%s: stored entries damaged", _nvsNamespace);
        Logger::log(Logger::ErrorLevel::ERROR, msg);
        return false;
    }
    _entries.swap(loadedList);
    return true;
}

bool DailySchedule::clear()
{
    {
        NvsStorage::Session session(_nvsNamespace, false);
        if (!NvsStorage::clearNamespace())
            return false;
    }
    EntryList empty;
    _entries.swap(empty);
    _hysteresis = 0.0f;
    _activeAbove = false;
    _name[0] = '\0';
    _measurement = MeasurementRef();
    return true;
}

DailySchedule::DecisionResult DailySchedule::decide(uint32_t seconds, std::optional<float> value, bool desiredOn) const
{
    const ScheduleEntry *entry = _entries.find(seconds);
    if (entry == nullptr)
        return DecisionResult::NO_ENTRY;
    if (entry->behavior == ScheduleEntry::Behavior::POWER_ON)
        return DecisionResult::POWER_ON;
    if (entry->behavior == ScheduleEntry::Behavior::POWER_OFF)
        return DecisionResult::POWER_OFF;

    // ON_DEMAND from here on
    if (!isValidHysteresis(_hysteresis))
        return DecisionResult::NO_HYSTERESIS;
    if (!value.has_value() || !std::isfinite(*value))
        return DecisionResult::NO_VALUE;
    if (*value >= entry->threshold)
        return _activeAbove ? DecisionResult::POWER_ON : DecisionResult::POWER_OFF;
    if (*value < entry->threshold - _hysteresis)
        return _activeAbove ? DecisionResult::POWER_OFF : DecisionResult::POWER_ON;

    // between threshold and hysteresis: keep current state
    return desiredOn ? DecisionResult::POWER_ON : DecisionResult::POWER_OFF;
}
bool DailySchedule::setNewSchedule(EntryList &entries)
{
    char csv[SCHEDULE_CSV_MAX] = {};
    if (!entries.toCsv(csv, sizeof(csv)))
        return false;

    NvsStorage::Session session(_nvsNamespace, false);
    if (!NvsStorage::writeString(CONFIG_KEY_SCHEDULE_ENTRIES, csv))
        return false;
    _entries.swap(entries);
    return true;
}

bool DailySchedule::setHysteresis(float hysteresis)
{
    if (!isValidHysteresis(hysteresis))
        return false;

    NvsStorage::Session session(_nvsNamespace, false);
    if (!NvsStorage::writeFloat(CONFIG_KEY_SCHEDULE_HYSTERESIS, hysteresis))
        return false;
    _hysteresis = hysteresis;
    return true;
}

bool DailySchedule::setActiveAbove(bool activeAbove)
{
    NvsStorage::Session session(_nvsNamespace, false);
    if (!NvsStorage::writeBool(CONFIG_KEY_SCHEDULE_ACTIVE_ABOVE, activeAbove))
        return false;
    _activeAbove = activeAbove;
    return true;
}

float DailySchedule::getHysteresis() const { return _hysteresis; }
bool DailySchedule::getActiveAbove() const { return _activeAbove; }
uint8_t DailySchedule::getRelayDeviceId() const { return _relayDeviceId; }
uint8_t DailySchedule::getRelayEntityIdx() const { return _relayEntityIdx; }
const char *DailySchedule::getName() const { return _name; }
MeasurementRef DailySchedule::getMeasurement() const { return _measurement; }

bool DailySchedule::setName(const char *name)
{
    if (name == nullptr || strlen(name) >= sizeof(_name))
        return false;

    NvsStorage::Session session(_nvsNamespace, false);
    if (!NvsStorage::writeString(CONFIG_KEY_SCHEDULE_NAME, name))
        return false;
    strlcpy(_name, name, sizeof(_name));
    return true;
}
bool DailySchedule::setMeasurement(const MeasurementRef &measurement)
{
    NvsStorage::Session session(_nvsNamespace, false);
    if (!NvsStorage::writeBytes(CONFIG_KEY_SCHEDULE_MEASUREMENT, &measurement, sizeof(measurement)))
        return false;
    _measurement = measurement;
    return true;
}