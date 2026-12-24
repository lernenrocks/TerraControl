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
                    relay->setDesiredOn(true);
                    relay->setLastDecision(now);
                    break;
                }
                case RelayMode::FORCED_OFF:
                {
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
                    if (on != relay->getActualOn() && !relay->isMinTimeOver(now))
                        on = relay->getActualOn(); // minimum time still running: keep the state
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