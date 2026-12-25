#pragma once

#include <Arduino.h>
#include <atomic>
#include "storage/NvsStorage.h"
#include "common/NetworkUtils.h"
#include <vector>
#include "devices/EntityBase.h"
#include "devices/DeviceType.h"
#include "devices/EntityType.h"
#include <ArduinoJson.h>

constexpr const size_t DEVICE_MAX = 10; ///< connection limit of the Soft-AP, shared by plugs and sensor nodes
constexpr const size_t DEVICE_NAME_LEN = 32;
constexpr const size_t DEVICE_USERNAME_LEN = 32;
constexpr const size_t DEVICE_PASSWORD_LEN = 64;
constexpr const size_t REQUEST_URI_LEN = 128;
constexpr const size_t MAX_REQUESTS_PER_DEVICE = 5;
constexpr const char CONFIG_KEY_DEVICE_NAME[] = "name";
constexpr const char CONFIG_KEY_DEVICE_MAC[] = "mac";
constexpr const char CONFIG_KEY_DEVICE_USERNAME[] = "username";
constexpr const char CONFIG_KEY_DEVICE_PASSWORD[] = "password";
constexpr const char CONFIG_KEY_DEVICE_TYPE[] = "devType";
constexpr const char CONFIG_KEY_ENTITY_COUNT[] = "entCount";
constexpr const char CONFIG_KEY_UPDATE_TIME[] = "updTime";
constexpr const unsigned long DEFAULT_UPDATE_TIME_MS= 10000;
constexpr const unsigned long OFFLINE_RETRY_MS = 30000;

/** @brief A finished request for the NetworkWorker, with the entity it belongs to. */
struct ApDeviceRequest{
    char uri[REQUEST_URI_LEN]={};
    uint8_t entityIdx=0; ///< position of entity
};
/**
 * @brief One physical device at the Soft-AP: identity, credentials, poll schedule and its entities.
 *
 * Created only by recover() (boot) and onboard(). Lives in the NVS namespace "apDev_<id>" together
 * with its entities. Holds no plan of its own: the NetworkWorker asks what is due and hands the
 * responses back.
 *
 * Owned by the ApDeviceRegistry; every access requires its Lock.
 */
class ApDevice
{
public:
    
    ~ApDevice(); ///< frees the object and its entities, NVS stays untouched
    // a copy would share the entity pointers - both destructors would delete them
    ApDevice(const ApDevice &) = delete;
    ApDevice &operator=(const ApDevice &) = delete;
    /** @brief Deletes the NVS data of a slot. The destructor never does that. */
    static bool erase(uint8_t id);
    /** @brief Loads a device from the NVS. nullptr if the slot is empty or defect. */
    static ApDevice *recover(uint8_t id);
    /**
     * @brief Creates a device from the onboarding JSON and stores it. nullptr on invalid data, the
     *        slot is erased again then.
     */
    static ApDevice *onboard(uint8_t id, JsonObjectConst data);

    uint8_t getId() const;
    bool getMac(uint8_t *buffer, size_t len) const;
    bool getUsername(char *buffer, size_t len) const;
    /**
     * @brief Reads the password from the NVS into the buffer, it is never kept in RAM.
     * @note The caller wipes the buffer after use: SecureUtils::ensureZero().
     */
    bool getPassword(char *buffer, size_t len) const;
    bool setPassword(const char *password);
    DeviceType getDeviceType() const;
    const char *getDeviceTypeString() const; ///< text literal from deviceTypeToString, safe to hold
    bool getName(char *buffer, size_t len) const;        ///< stored name, may be ""
    bool getDefaultName(char *buffer, size_t len) const; ///< suggestion, never stored by itself
    bool setName(const char *name);
    /**
     * @brief Hands a successful status response to all entities and marks the device as online.
     * @param data response to getStatusRequest()
     */
    bool applyResponse(JsonObjectConst data, unsigned long now);
    bool isOnline() const;
    void setOnline(bool online, unsigned long now);
    unsigned long getLastSeen() const;
    /**
     * @brief The entity at this position, only valid as long as the registry lock is held.
     *
     * The position always equals the NVS index ("e<idx>_"): an entity that could not be loaded
     * keeps its position as nullptr instead of letting the following ones shift.
     * @return may be nullptr even for idx < getEntityCount(): treat that like a missing entity
     *         (schedule without measurement), never fall back to another index
     */
    EntityBase *getEntity(const uint8_t idx) const;
    uint8_t getEntityCount() const; ///< number of positions, including entities that failed to load
    /** @brief Type of the entity at this position, NONE if it is missing. */
    EntityType getEntityType(const uint8_t idx) const;
    /** @brief true if the slot is occupied in the NVS, even if the device cannot be loaded. */
    static bool hasData(uint8_t id);

    /** @brief Last time the connected device was asked, successful or not. 0: not since boot. */
    unsigned long getLastTry()const;
    void setLastTry(unsigned long now);
    /** @brief Poll interval in ms while online (offline: OFFLINE_RETRY_MS). */
    long getUpdateTime()const;
    bool setUpdateTime(long updateTime);
    /**
     * @brief Collects the switch requests that are due now. None while offline: status first.
     * @return number of requests written, at most max
     */
    uint8_t getDueRequests(unsigned long now, ApDeviceRequest *requests, uint8_t max) const;
    /** @brief true if the device has to be asked for its status now. */
    bool isStatusDue(unsigned long now) const;    
    /** @brief URI of the status request; false if this firmware does not know the device type. */
    bool getStatusRequest(char *buffer, size_t len) const;
    /** @brief Reports a request as successfully sent to the entity it came from. */
    void confirmRequest(const ApDeviceRequest &request, unsigned long now);

    /**
     * @brief Current value of a measurement entity.
     * @param raw true: without scale and offset
     * @return false if the device is offline, the entity is no measurement or its value is invalid
     */
    bool readSensor(float &value, bool raw, uint8_t entityIdx) const;
private:
    explicit ApDevice(const uint8_t id);
    std::vector<EntityBase *> entities; ///< position = NVS index, nullptr = could not be loaded
    static void nvsNamespace(uint8_t id, char *buffer, size_t len);
    const uint8_t _id;
    // NVS values mirrored in RAM - loaded once, NVS only touched again by setters.
    // Not atomic: access is protected by ApDeviceRegistry::Lock. The password is a secret
    // and deliberately NOT mirrored - it is read from the NVS on every getPassword().    
    uint8_t _mac[MAC_LEN] = {};
    char _username[DEVICE_USERNAME_LEN] = {};
    char _name[DEVICE_NAME_LEN] = {};
    DeviceType _deviceType = DeviceType::NONE;
    std::atomic<bool> _online{false};
    std::atomic<unsigned long> _lastSeen{0};
    std::atomic<unsigned long> _lastTry{0};
    std::atomic<long> _updateTime{DEFAULT_UPDATE_TIME_MS};


    bool load();
    bool write(JsonObjectConst data);

    EntityBase *recoverEntity(EntityType type, uint8_t idx);
    EntityBase *onboardEntity(JsonObjectConst data, uint8_t idx);
};
