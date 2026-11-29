#include "control/Controller.h"
#include "devices/ApDeviceRegistry.h"
#include "devices/ApDeviceRelayBase.h"

namespace
{
    // ---------- PROOF OF CONCEPT: one hardcoded rule DHT22 (id set in main.cpp) -> relay at device 0, position 0 ----------
    // Lamp warms the sensor: on below POC_THRESHOLD, off above POC_THRESHOLD + POC_HYSTERESIS,
    // in between the last decision is kept (no flicker around one switching point).
    constexpr uint8_t POC_DEVICE = 0;
    constexpr uint8_t POC_ENTITY = 0;
    constexpr float POC_THRESHOLD = 28.0f;
    constexpr float POC_HYSTERESIS = 2.0f;
    float pocTemperature = 0.0f; // written and read on the loop task only - no lock needed
    bool pocValid = false;
}

namespace Controller
{
    void setPocTemperature(float value, bool valid)
    {
        pocTemperature = value;
        pocValid = valid;
    }

    void update(unsigned long now)
    {
        ApDeviceRegistry::Lock lock;
        for (uint8_t id=0;id<DEVICE_MAX; id++)
        {
            ApDevice *device =ApDeviceRegistry::find(lock,id);
            if(!device)//no device with this id in registry
                continue;
            for (uint8_t entityIdx = 0; entityIdx<device->getEntityCount();entityIdx++)
            {
                EntityBase *entity =device->getEntity(entityIdx);
                if(!entity)//no entity with this idx 
                    continue;
                ApDeviceRelayBase *relay =entity->as<ApDeviceRelayBase>();
                if(!relay)//entity is not a relay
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
                        // PROOF OF CONCEPT - invalid temperature: no decision, lastDecision ages,
                        // the failsafe is no longer renewed (safety rule of 2026-10-18)
                        if (id == POC_DEVICE && entityIdx == POC_ENTITY && pocValid)
                        {
                            bool on = relay->getDesiredOn(); // between the switching points: keep
                            if (pocTemperature < POC_THRESHOLD)
                                on = true;
                            else if (pocTemperature > POC_THRESHOLD + POC_HYSTERESIS)
                                on = false;
                            relay->setDesiredOn(on);
                            relay->setLastDecision(now);
                        }
                        break;
                    }
                    case RelayMode::NOT_IN_LIST:
                    //nothing
                    break;
                }
            }
        }
    }
}