#include "control/Controller.h"
#include "devices/ApDeviceRegistry.h"
#include "devices/ApDeviceRelayBase.h"

namespace Controller
{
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
                        break; // no schedule yet: decides nothing
                    case RelayMode::NOT_IN_LIST:
                    //nothing
                    break;
                }
            }
        }
    }
}