#include "StatusLog.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "common/HardwareVariant.h"
#include "common/Logger.h"
#include "devices/ApDeviceRegistry.h"
#include "devices/ApDeviceRelayBase.h"
#include "devices/ApDeviceSensor.h"
#include "sensors/SensorManager.h"

namespace
{
    constexpr unsigned long STATUS_LOG_MS = 10000;
    constexpr size_t STATUS_LINE_LEN = 512; // one line per device, a power strip needs the room

    // appends formatted text to a fixed buffer, never writes past its end (truncates instead)
    void appendf(char *buffer, size_t len, const char *format, ...)
    {
        const size_t used = strlen(buffer);
        if (used + 1 >= len)
            return;
        va_list args;
        va_start(args, format);
        vsnprintf(buffer + used, len - used, format, args);
        va_end(args);
    }
}

namespace StatusLog
{
    // Every STATUS_LOG_MS one line with all local sensors of the hardware variant. An invalid
    // sensor shows its last reading in brackets: nan = DHT22 does not answer, 0 or 4095 = analog
    // pin at the rail, any other analog value = not calibrated.
    void logSensors(unsigned long now)
    {
        static unsigned long lastLog = 0;
        if (now - lastLog < STATUS_LOG_MS)
            return;
        lastLog = now;
        char line[STATUS_LINE_LEN] = "sensors";
        for (const SensorDefinition &def : SENSORS)
        {
            float value = 0.0f;
            const bool valid = SensorManager::readSensor(value, false, def.sensorId, now);
            appendf(line, sizeof(line), valid ? " | %u (pin %u) %.1f" : " | %u (pin %u) invalid (%.1f)",
                    def.sensorId, def.pin, value);
        }
        Logger::log(Logger::ErrorLevel::MESSAGE, line);
    }

    // Every STATUS_LOG_MS one line per device: online state, relay state and every measurement.
    // The line is built under the registry lock and logged after it is released - logging may
    // block on a full serial buffer and must not hold up the NetworkWorker or the controller.
    void logDevices(unsigned long now)
    {
        static unsigned long lastLog = 0;
        if (now - lastLog < STATUS_LOG_MS)
            return;
        lastLog = now;
        for (uint8_t id = 0; id < DEVICE_MAX; id++)
        {
            char line[STATUS_LINE_LEN] = {};
            {
                ApDeviceRegistry::Lock lock;
                ApDevice *device = ApDeviceRegistry::find(lock, id);
                if (device == nullptr)
                    continue;
                appendf(line, sizeof(line), "dev %u %s", id, device->isOnline() ? "online" : "OFFLINE");
                if (device->getLastSeen() == 0)
                    appendf(line, sizeof(line), " (never seen)");
                else
                    appendf(line, sizeof(line), " (seen %lus ago)", (now - device->getLastSeen()) / 1000);

                for (uint8_t idx = 0; idx < device->getEntityCount(); idx++)
                {
                    EntityBase *entity = device->getEntity(idx);
                    if (entity == nullptr)
                    {
                        appendf(line, sizeof(line), " | e%u not loaded", idx);
                        continue;
                    }
                    char name[ENTITY_NAME_LEN] = {};
                    entity->getName(name, sizeof(name));
                    if (ApDeviceRelayBase *relay = entity->as<ApDeviceRelayBase>())
                    {
                        appendf(line, sizeof(line), " | %s actual=%s desired=%s %s", name,
                                relay->getActualOn() ? "on" : "off", relay->getDesiredOn() ? "on" : "off",
                                relayModeToString(relay->getMode()));
                    }
                    else if (ApDeviceSensor *sensor = entity->as<ApDeviceSensor>())
                    {
                        float value = 0;
                        if (sensor->read(value, false))
                            appendf(line, sizeof(line), " | %s %.*f %s", name, sensor->getPrecision(), value, sensor->getUnit());
                        else
                            appendf(line, sizeof(line), " | %s invalid", name);
                    }
                }
            }
            Logger::log(Logger::ErrorLevel::MESSAGE, line);
        }
    }
}
