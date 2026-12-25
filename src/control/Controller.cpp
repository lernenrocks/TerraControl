#include <optional>
#include "control/MeasurementRef.h"
#include "sensors/SensorManager.h"
#include "common/Logger.h"

#include "control/Controller.h"
#include "devices/ApDeviceRegistry.h"
#include "devices/ApDeviceRelayBase.h"

#include <new>
#include <vector>
#include "control/DailySchedule.h"
namespace
{
    std::vector<DailySchedule *> schedules; // protected by the registry lock

    DailySchedule *findSchedule(uint8_t deviceId, uint8_t entityIdx)
    {
        for (DailySchedule *ds : schedules)
        {
            if (ds->getRelayDeviceId() == deviceId && ds->getRelayEntityIdx() == entityIdx)
                return ds;
        }
        return nullptr;
    }
    void addSchedules(const ApDevice &device)
    {
        for (uint8_t entityIdx = 0; entityIdx < device.getEntityCount(); entityIdx++)
        {
            EntityBase *entity = device.getEntity(entityIdx);
            if (!entity || !entity->as<ApDeviceRelayBase>())
                continue;

            DailySchedule *schedule = new (std::nothrow) DailySchedule(device.getId(), entityIdx);
            if (!schedule)
            {
                Logger::log(Logger::ErrorLevel::ERROR, "no memory for the schedule of a relay");
                continue;
            }
            schedule->load();
            schedules.push_back(schedule);
        }
    }

    // Only the change of desiredOn: call it before setDesiredOn().
    // held: the schedule wants the opposite, the minimum time is still running
    void logDecision(uint8_t deviceId, const ApDeviceRelayBase &relay, bool on, bool held, std::optional<float> value)
    {
        if (on == relay.getDesiredOn())
            return;
        char name[ENTITY_NAME_LEN] = {};
        relay.getName(name, sizeof(name));
        char measured[24] = {}; // stays empty without a measurement
        if (value)
            snprintf(measured, sizeof(measured), ", value %.1f", *value);
        char msg[128] = {};
        snprintf(msg, sizeof(msg), "apDev_%u %s: %s %s (%s%s)", deviceId, name, held ? "minimum time running, stays" : "switch",
                 on ? "on" : "off", relayModeToString(relay.getMode()), measured);
        Logger::log(Logger::ErrorLevel::MESSAGE, msg);
    }

    std::optional<float> readMeasurement(const ApDeviceRegistry::Lock &lock, const MeasurementRef &ref, unsigned long now)
    {
        float value = 0.0f;
        bool valid = false;

        switch (ref.source)
        {
        case MeasurementRef::Source::NONE:
            break;
        case MeasurementRef::Source::LOCAL:
            valid = SensorManager::readSensor(value, false, ref.localSensorId, now);
            break;
        case MeasurementRef::Source::REMOTE:
        {
            ApDevice *device = ApDeviceRegistry::find(lock, ref.remoteDeviceId);
            valid = device && device->readSensor(value, false, ref.remoteEntityIdx);
            break;
        }
        }
        if (!valid)
            return std::nullopt;
        return value;
    }
}
namespace Controller
{
    void init()
    {
        ApDeviceRegistry::Lock lock;
        for (uint8_t id = 0; id < DEVICE_MAX; id++)
        {
            ApDevice *device = ApDeviceRegistry::find(lock, id);
            if (device)
                addSchedules(*device);
        }
    }
    bool removeDevice(const ApDeviceRegistry::Lock &lock, uint8_t deviceId)
    {
        for (size_t i=0;i<schedules.size();)
        {
            DailySchedule *schedule = schedules[i];
            if(schedule->getRelayDeviceId()==deviceId)
            {
                if(!schedule->clear())
                    return false;
                delete schedule;
                schedules.erase(schedules.begin()+i);
                continue;
            }
        const MeasurementRef ref = schedule->getMeasurement();
        if(ref.source == MeasurementRef::Source::REMOTE && ref.remoteDeviceId == deviceId)
        {
            if(!schedule->setMeasurement(MeasurementRef()))
                return false;
        }
        i++;
        }
        return ApDeviceRegistry::remove(deviceId);
    }
    void update(unsigned long now, std::optional<uint32_t> dayTimeSeconds)
    {
        ApDeviceRegistry::Lock lock;
        for (uint8_t id = 0; id < DEVICE_MAX; id++)
        {
            ApDevice *device = ApDeviceRegistry::find(lock, id);
            if (!device) // no device with this id in registry
                continue;
            for (uint8_t entityIdx = 0; entityIdx < device->getEntityCount(); entityIdx++)
            {
                EntityBase *entity = device->getEntity(entityIdx);
                if (!entity) // no entity with this idx
                    continue;
                ApDeviceRelayBase *relay = entity->as<ApDeviceRelayBase>();
                if (!relay) // entity is not a relay
                    continue;
                switch (relay->getMode())
                {
                case RelayMode::FORCED_ON:
                {
                    logDecision(id, *relay, true, false, std::nullopt);
                    relay->setDesiredOn(true);
                    relay->setLastDecision(now);
                    break;
                }
                case RelayMode::FORCED_OFF:
                {
                    logDecision(id, *relay, false, false, std::nullopt);
                    relay->setDesiredOn(false);
                    relay->setLastDecision(now);
                    break;
                }
                case RelayMode::AUTO:
                {
                    DailySchedule *schedule = findSchedule(id, entityIdx);
                    if (!schedule || !dayTimeSeconds)
                        break;
                    std::optional<float> value = readMeasurement(lock, schedule->getMeasurement(), now);
                    DailySchedule::DecisionResult result = schedule->decide(*dayTimeSeconds, value, relay->getDesiredOn());
                    if (result != DailySchedule::DecisionResult::POWER_ON && result != DailySchedule::DecisionResult::POWER_OFF)
                        break;
                    bool on = result == DailySchedule::DecisionResult::POWER_ON;
                    const bool held = on != relay->getActualOn() && !relay->isMinTimeOver(now);
                    if (held)
                        on = relay->getActualOn(); // minimum time still running: keep the state
                    logDecision(id, *relay, on, held, value);
                    relay->setDesiredOn(on);
                    relay->setLastDecision(now);
                    break;
                }
                case RelayMode::NOT_IN_LIST:
                    // nothing
                    break;
                }
            }
        }
    }
}