#pragma once
#include "devices/ApDevice.h"
#include <Arduino.h>
#include <ArduinoJson.h>

/**
 * @brief Holds all devices at the Soft-AP, index = device id. Knows neither relays nor sensors.
 *
 * Access rule (NetworkWorker, Controller and later ApiWorker share the devices):
 * - Every call below except init() requires a held Lock - the functions do not lock themselves,
 *   same as NvsStorage's read/write functions require an open Session.
 * - find() takes the Lock as a parameter: it is the only way to get an ApDevice* (and through
 *   getEntity() an EntityBase*), so the compiler refuses any access without a Lock.
 *   The parameter is never used inside, it only proves that the caller holds one.
 * - An ApDevice* or EntityBase* from the registry is only valid while that Lock is held.
 *   Never keep one across a wait (TCP request, vTaskDelay): copy what you need, release the Lock,
 *   and find() the device again afterwards - it may have been removed or replaced meanwhile.
 * - Lock order: Lock first, NvsStorage::Session second, never the other way round (deadlock).
 */
namespace ApDeviceRegistry
{
    /**
     * @brief Holds the registry mutex as long as the object lives.
     * @note Give it a name: "Lock lock;". "Lock();" is released at once. Not recursive.
     */
    class Lock
    {
    public:
        Lock();
        ~Lock();
        Lock(const Lock &) = delete;
        Lock &operator=(const Lock &) = delete;
    };

    /**
     * @brief Creates the mutex and loads all devices from the NVS. Boot only, before any task uses
     *        the registry; needs no Lock. A slot that cannot be loaded stays occupied (defect).
     */
    void init();
    /**
     * @brief Onboards a device into the first free slot. For a known MAC only the password is replaced,
     *        settings and schedules stay.
     * @param data onboarding JSON, see ApDevice::write()
     */
    bool create(JsonObjectConst data);
    /**
     * @brief Deletes a device including its NVS data, also a defect slot.
     * @note Call Controller::removeDevice() instead, it cleans up the schedules first.
     */
    bool remove(uint8_t id);
    ApDevice *find(const Lock &, uint8_t id);
    ApDevice *find(const Lock &, const uint8_t *mac);
    bool getMac(uint8_t id, uint8_t *buffer, size_t len);
    /** @brief Number of slots without a device and without NVS data. */
    uint8_t getFreeSlots();
}
