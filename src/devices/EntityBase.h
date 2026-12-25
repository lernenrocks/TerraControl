#pragma once

#include "storage/NvsStorage.h"
#include "devices/EntityType.h"
#include "devices/Capability.h"
#include <ArduinoJson.h>

constexpr const uint8_t ENTITY_NAME_LEN = 32;
constexpr size_t ENTITY_KEY_NAME_MAX = 10;   ///< "e254_" + 10 = 15 characters
constexpr const char CONFIG_KEY_ENTITY_NAME[] = "name";
static_assert(sizeof(CONFIG_KEY_ENTITY_NAME) - 1 <= ENTITY_KEY_NAME_MAX, "entity key name too long");
constexpr const char CONFIG_KEY_ENTITY_TYPE[] = "type";
static_assert(sizeof(CONFIG_KEY_ENTITY_TYPE) - 1 <= ENTITY_KEY_NAME_MAX, "entity key name too long");

struct ApDeviceRequest;


/**
 * @brief One thing a device can do or measure (relay output, measured value).
 *
 * NVS layout: an entity has no namespace of its own - it lives in its device's namespace,
 * every key prefixed with its index ("e<idx>_<key>", e.g. "e0_name"). The number of
 * namespaces therefore does not grow with the number of entities (NVS limit: 254 per partition).
 * NVS keys are limited to 15 characters: with the longest prefix "e254_" a key name may have 10,
 * so every entity index a uint8_t can hold works. No entity key name may exceed 10 characters.
 *
 * Belongs to an ApDevice; every access requires the ApDeviceRegistry::Lock.
 */
class EntityBase
{
public:
    virtual ~EntityBase() = default;
    /** @brief Lets the device pick the concrete class at boot, before the entity exists. */
    static EntityType readType(const char *deviceNamespace, uint8_t idx);
    /**
     * @brief Takes this entity's part out of the status response of the whole device.
     * @return false if the part is missing or has the wrong type. Never guess a value.
     */
    virtual bool applyResponse(JsonObjectConst data) = 0;

    uint8_t getIndex() const;
    /** @brief Loaded once at construction, RAM-only afterwards - no NVS access on every poll. */
    EntityType getType() const;
    bool getName(char *buffer, size_t len) const;
    bool setName(const char *name);

    /** @brief Writes the request that is due now, if there is one. Default: never. */
    virtual bool getDueRequest(unsigned long now, ApDeviceRequest &request) const {return false;}
    /** @brief The request from getDueRequest() was sent successfully. */
    virtual void confirmRequest(unsigned long now){}
    /** @brief Asks for a capability, e.g. `as<ApDeviceRelayBase>()`. nullptr: the entity cannot do that. */
    template <class T>
    T *as() {return static_cast<T *>(getCapability(T::CAPABILITY));}


protected:
    EntityBase(const char *deviceNamespace, uint8_t idx, EntityType type);
    virtual bool load()=0;
    virtual bool write(JsonObjectConst data)=0;
    const char *nvsNamespace() const;
    /** @brief Builds this entity's prefixed key ("e<idx>_<key>") */
    void nvsKey(const char *key, char *buffer, size_t len) const;
    /**
     * @brief Answers `as<T>()`.
     * @note Return `static_cast<Interface *>(this)`, never plain "this": with multiple inheritance the
     *       second base starts at another address, and the void* would silently point to the wrong part.
     */
    virtual void *getCapability(Capability) {return nullptr;}

private:
    static void buildKey(uint8_t idx, const char *key, char *buffer, size_t len);
    uint8_t _idx = 0;
    EntityType _type=EntityType::NONE;
    char _nvsNamespace[NvsStorage::NVS_KEY_LEN] = {};
    // NVS value mirrored in RAM, protected by ApDeviceRegistry::Lock (not atomic)
    char _name[ENTITY_NAME_LEN] = {};
};
