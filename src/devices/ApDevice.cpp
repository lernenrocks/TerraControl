#include "devices/ApDevice.h"
#include "devices/ApDeviceSensor.h"
#include "common/SecureUtils.h"
#include "storage/NvsStorage.h"
#include <Arduino.h>
#include "common/Logger.h"
#include "devices/EntityType.h"
#include "devices/ShellyGen2Relay.h"

namespace
{
    enum class EntityClass : uint8_t
    {
        NONE, // no class in this firmware
        SHELLY_GEN2_RELAY,
        SENSOR
    };

    // The only place that says which class handles an EntityType. Boot and onboarding both use
    // it: a type known to one of them only would be lost after the next restart.
    EntityClass entityClassOf(EntityType type)
    {
        switch (type)
        {
        case EntityType::SHELLY_GEN2_RELAY: // fall through
        case EntityType::SHELLY_GEN3_RELAY:
        case EntityType::SHELLY_GEN3_PLUG_S:
            return EntityClass::SHELLY_GEN2_RELAY;
        case EntityType::POWER:
        case EntityType::ENERGY:
        case EntityType::TEMPERATURE:
        case EntityType::UPTIME:
        case EntityType::RSSI:
        case EntityType::SWITCH_CYCLES:
            return EntityClass::SENSOR;
        default:
            return EntityClass::NONE;
        }
    }
}

ApDevice::ApDevice(const uint8_t id) : _id(id) {}

ApDevice *ApDevice::recover(uint8_t id)
{
    ApDevice *device = new (std::nothrow) ApDevice(id);
    if (!device)
        return nullptr;
    if (!device->load())
    {
        delete device;
        return nullptr;
    }
    return device;
}
ApDevice *ApDevice::onboard(uint8_t id, JsonObjectConst data)
{
    ApDevice *device = new (std::nothrow) ApDevice(id);
    if (!device)
        return nullptr;
    if (!device->write(data))
    {
        device->erase(id);
        delete device;
        return nullptr;
    }
    return device;
}
bool ApDevice::load()
{
    char ns[NvsStorage::NVS_KEY_LEN] = {};
    nvsNamespace(_id, ns, sizeof(ns));
    uint8_t entityCount = 0;
    {
        NvsStorage::Session session(ns, true);

        if (!NvsStorage::readBytes(CONFIG_KEY_DEVICE_MAC, _mac, sizeof(_mac)))
            return false;
        if (!NvsStorage::readString(CONFIG_KEY_DEVICE_USERNAME, _username, sizeof(_username)))
        {
            char msg[64] = {};
            snprintf(msg, sizeof(msg), "no Username in ApDevice id: %d", _id);
            Logger::log(Logger::ErrorLevel::ERROR, msg);
        }
        NvsStorage::readString(CONFIG_KEY_DEVICE_NAME, _name, sizeof(_name)); // optional, empty if missing
        int type = 0;
        if (NvsStorage::readInt(CONFIG_KEY_DEVICE_TYPE, type) && type >= 0 && type <= UINT8_MAX)
        {
            _deviceType = static_cast<DeviceType>(type);
        }
        else
        {
            char msg[64] = {};
            snprintf(msg, sizeof(msg), "no type in ApDevice id: %d", _id);
            Logger::log(Logger::ErrorLevel::ERROR, msg);
            _deviceType = DeviceType::NONE;
        }
        // write() never stores a device without entities - a missing or invalid count is an
        // NVS fault. load() fails, the NVS stays untouched and the slot counts as defective
        // (hasData() is still true), until the user looks at it.
        int count = 0;
        if (!NvsStorage::readInt(CONFIG_KEY_ENTITY_COUNT, count) || count <= 0 || count > UINT8_MAX)
        {
            char msg[64] = {};
            snprintf(msg, sizeof(msg), "WiFi Device %d invalid entity count", _id);
            Logger::log(Logger::ErrorLevel::ERROR, msg);
            return false;
        }
        long updateTime = 0;
        if (NvsStorage::readLong(CONFIG_KEY_UPDATE_TIME, updateTime))
        {
            if (updateTime > 0)
            {
                _updateTime = updateTime;
            }
        }
        entityCount = static_cast<uint8_t>(count);
    }

    // The device session is closed - each entity reads its prefixed keys from the device
    // namespace in its own session, one at a time (NvsStorage's semaphore does not nest).
    entities.reserve(entityCount);
    for (uint8_t i = 0; i < entityCount; i++)
    {
        EntityBase *entity = recoverEntity(EntityBase::readType(ns, i), i);
        if (!entity)
        {
            char msg[64] = {};
            snprintf(msg, sizeof(msg), "WiFi Device %d entity %d could not be loaded", _id, i);
            Logger::log(Logger::ErrorLevel::ERROR, msg);
        }
        // nullptr is pushed on purpose: skipping it would shift every following entity one
        // position down, and a rule would silently read/switch the wrong one. Its NVS keys stay
        // untouched, so a firmware that knows the type loads it again at the same position.
        entities.push_back(entity);
    }
    return true;
}
EntityBase *ApDevice::recoverEntity(EntityType type, uint8_t idx)
{
    char ns[NvsStorage::NVS_KEY_LEN] = {};
    nvsNamespace(_id, ns, sizeof(ns));
    switch (entityClassOf(type))
    {
    case EntityClass::SHELLY_GEN2_RELAY:
        return ShellyGen2Relay::recover(ns, idx, type);
    case EntityClass::SENSOR:
        return ApDeviceSensor::recover(ns, idx, type);
    case EntityClass::NONE:
        return nullptr;
    }
    return nullptr;
}
EntityBase *ApDevice::onboardEntity(JsonObjectConst data, uint8_t idx)
{
    EntityType type = entityTypeFromString(data["type"] | "");
    char ns[NvsStorage::NVS_KEY_LEN] = {};
    nvsNamespace(_id, ns, sizeof(ns));
    switch (entityClassOf(type))
    {
    case EntityClass::SHELLY_GEN2_RELAY:
        return ShellyGen2Relay::onboard(ns, idx, type, data);
    case EntityClass::SENSOR:
        return ApDeviceSensor::onboard(ns, idx, type, data);
    case EntityClass::NONE:
        return nullptr;
    }
    return nullptr;
}
// Onboarding: builds a new device from the JSON the worker assembled:
// {
//   "type": "Shelly Gen2/3",         text of deviceTypeToString
//   "mac": "8cbfeaa03350",           12 hex characters, no separators
//   "username": "admin",
//   "password": "...",
//   "name": "Heating",               optional
//   "entities": [                    one object per entity, the position is the index
//     { "type": "Shelly Gen3 Plug S", ... config of this entity ... }
//   ]
// }
// Device attributes are checked before writing
bool ApDevice::write(JsonObjectConst data)
{
    const char *macText = data["mac"] | "";
    const char *username = data["username"] | "";
    const char *password = data["password"] | "";
    const char *name = data["name"] | "";
    const DeviceType deviceType = deviceTypeFromString(data["type"] | "");
    JsonArrayConst entityData = data["entities"].as<JsonArrayConst>();
    const size_t entityCount = entityData.size();

    uint8_t mac[MAC_LEN] = {};

    bool valid = strlen(macText) == MAC_STRING_LEN - 1 && NetworkUtils::macCharToBytes(mac, macText);
    valid = valid && strlen(username) > 0 && strlen(username) < DEVICE_USERNAME_LEN;
    valid = valid && strlen(password) > 0 && strlen(password) < DEVICE_PASSWORD_LEN;
    valid = valid && strlen(name) < DEVICE_NAME_LEN;
    valid = valid && deviceType != DeviceType::NONE;
    valid = valid && entityCount > 0 && entityCount <= UINT8_MAX;
    if (!valid)
    {
        char msg[64] = {};
        snprintf(msg, sizeof(msg), "WiFi Device %d invalid onboarding data", _id);
        Logger::log(Logger::ErrorLevel::ERROR, msg);
        return false;
    }

    char ns[NvsStorage::NVS_KEY_LEN] = {};
    nvsNamespace(_id, ns, sizeof(ns));
    {
        NvsStorage::Session session(ns, false);
        NvsStorage::writeBytes(CONFIG_KEY_DEVICE_MAC, mac, sizeof(mac));
        NvsStorage::writeString(CONFIG_KEY_DEVICE_USERNAME, username);
        NvsStorage::writeString(CONFIG_KEY_DEVICE_PASSWORD, password);
        NvsStorage::writeInt(CONFIG_KEY_DEVICE_TYPE, static_cast<int>(deviceType));
        NvsStorage::writeInt(CONFIG_KEY_ENTITY_COUNT, static_cast<int>(entityCount));
        // entity types are written by each entity under its own prefixed keys, not here
        NvsStorage::writeString(CONFIG_KEY_DEVICE_NAME, name); // "" is a valid name
    }
    // mirror into RAM
    memcpy(_mac, mac, sizeof(_mac));
    strlcpy(_username, username, sizeof(_username));
    strlcpy(_name, name, sizeof(_name));
    _deviceType = deviceType;

    // The session is closed, the entities may open their own
    entities.reserve(entityCount);
    uint8_t index = 0;
    for (JsonVariantConst item : entityData)
    {
        EntityBase *entity = onboardEntity(item.as<JsonObjectConst>(), index);
        if (!entity)
            return false;
        entities.push_back(entity);
        index++;
    }
    return true;
}
ApDevice::~ApDevice()
{
    for (EntityBase *entity : entities)
        delete entity; // delete on nullptr is a no-op
}
bool ApDevice::erase(uint8_t id)
{
    char ns[NvsStorage::NVS_KEY_LEN] = {};
    nvsNamespace(id, ns, sizeof(ns));
    NvsStorage::Session session(ns, false);
    return NvsStorage::clearNamespace();
}

// The device answered a status request: it is reachable. The MAC in the response is not checked:
// resolveIp() looks up the IP by MAC right before the request, and another device at that IP
// would fail the Digest Auth. Each entity checks on its own whether the data fits.
bool ApDevice::applyResponse(JsonObjectConst data, unsigned long now)
{
    setOnline(true, now);
    for (EntityBase *entity : entities)
    {
        if (entity)
        {
            entity->applyResponse(data);
        }
    }
    return true;
}

uint8_t ApDevice::getId() const { return _id; }

bool ApDevice::getMac(uint8_t *buffer, size_t len) const
{
    if (!buffer || len < MAC_LEN)
        return false;
    memcpy(buffer, _mac, MAC_LEN);
    return true;
}

bool ApDevice::getUsername(char *buffer, size_t len) const
{
    if (!buffer || len < DEVICE_USERNAME_LEN || _username[0] == '\0')
        return false;
    strlcpy(buffer, _username, len);
    return true;
}

// The password is a secret: read from the NVS on demand, never kept in RAM by this class.
// The caller wipes the buffer after use (SecureUtils::ensureZero).
bool ApDevice::getPassword(char *buffer, size_t len) const
{
    if (!buffer || len < DEVICE_PASSWORD_LEN)
        return false;
    char ns[NvsStorage::NVS_KEY_LEN] = {};
    nvsNamespace(_id, ns, sizeof(ns));
    NvsStorage::Session session(ns, true);
    return NvsStorage::readString(CONFIG_KEY_DEVICE_PASSWORD, buffer, len);
}
bool ApDevice::setPassword(const char *password)
{
    if (!password || strlen(password) == 0 || strlen(password) >= DEVICE_PASSWORD_LEN)
        return false;
    char ns[NvsStorage::NVS_KEY_LEN] = {};
    nvsNamespace(_id, ns, sizeof(ns));
    NvsStorage::Session session(ns, false);
    return NvsStorage::writeString(CONFIG_KEY_DEVICE_PASSWORD, password);
}

DeviceType ApDevice::getDeviceType() const
{
    return _deviceType;
}

const char *ApDevice::getDeviceTypeString() const
{
    return deviceTypeToString(getDeviceType());
}

// Exactly the stored name, "" included - no substitute.
bool ApDevice::getName(char *buffer, size_t len) const
{
    if (!buffer || len < DEVICE_NAME_LEN)
        return false;
    strlcpy(buffer, _name, len);
    return true;
}

// A suggestion only (e.g. placeholder in the GUI) - never written to the NVS by itself.
bool ApDevice::getDefaultName(char *buffer, size_t len) const
{
    if (!buffer || len < DEVICE_NAME_LEN)
        return false;
    snprintf(buffer, len, "WiFi Device %d", _id);
    return true;
}

bool ApDevice::setName(const char *name)
{
    if (!name || strlen(name) >= DEVICE_NAME_LEN)
        return false;
    char ns[NvsStorage::NVS_KEY_LEN] = {};
    nvsNamespace(_id, ns, sizeof(ns));
    NvsStorage::Session session(ns, false);
    if (!NvsStorage::writeString(CONFIG_KEY_DEVICE_NAME, name))
        return false;
    strlcpy(_name, name, sizeof(_name)); // RAM only after the NVS write succeeded
    return true;
}

bool ApDevice::isOnline() const { return _online; }

void ApDevice::setOnline(bool online, unsigned long now)
{
    _online = online;
    if (online)
        _lastSeen = now;
}

unsigned long ApDevice::getLastSeen() const { return _lastSeen; }

// The entities are created in the load() or onboard() and never change afterwards.
EntityBase *ApDevice::getEntity(const uint8_t idx) const
{
    if (idx >= entities.size())
        return nullptr;
    return entities[idx];
}

uint8_t ApDevice::getEntityCount() const
{
    return static_cast<uint8_t>(entities.size());
}

EntityType ApDevice::getEntityType(const uint8_t idx) const
{
    EntityBase *entity = getEntity(idx);
    return entity ? entity->getType() : EntityType::NONE;
}
bool ApDevice::hasData(uint8_t id)
{
    char ns[NvsStorage::NVS_KEY_LEN] = {};
    nvsNamespace(id, ns, sizeof(ns));
    NvsStorage::Session session(ns, true);
    return NvsStorage::hasKey(CONFIG_KEY_DEVICE_TYPE);
}

unsigned long ApDevice::getLastTry() const { return _lastTry; }
void ApDevice::setLastTry(unsigned long now) { _lastTry = now; }
long ApDevice::getUpdateTime() const { return _updateTime; }
bool ApDevice::setUpdateTime(long updateTime)
{
    if (updateTime <= 0)
    {
        Logger::log(Logger::ErrorLevel::WARN, "updateTime could not be less or equal zero");
        return false;
    }
    char ns[NvsStorage::NVS_KEY_LEN] = {};
    nvsNamespace(_id, ns, sizeof(ns));
    NvsStorage::Session session(ns, false);
    if (NvsStorage::writeLong(CONFIG_KEY_UPDATE_TIME, updateTime))
    {
        _updateTime = updateTime;
        return true;
    }
    return false;
}
uint8_t ApDevice::getDueRequests(unsigned long now, ApDeviceRequest *requests, uint8_t max) const
{
    if(max==0 || !_online) return 0;
    uint8_t count =0;
    for (auto entity:entities){
        if(entity==nullptr){
            continue;
        }
        if(entity->getDueRequest(now,requests[count])){
            count++;
            if(count==max){
                return count;
            }
        }
    }
    return count;
}
bool ApDevice::isStatusDue(unsigned long now)const{
    if(_lastTry==0) return true;
    return now -_lastTry >= (_online ? static_cast<unsigned long>(_updateTime) : OFFLINE_RETRY_MS);
}
bool ApDevice::getStatusRequest(char *buffer, size_t len) const{
    return deviceTypeToStatusRequest(_deviceType,buffer,len);
}
void ApDevice::confirmRequest(const ApDeviceRequest &request, unsigned long now){
    EntityBase *entity=getEntity(request.entityIdx);
    if(entity!=nullptr) entity->confirmRequest(now);
}
bool ApDevice::readSensor(float &value, bool raw, uint8_t entityIdx) const
{
    if (!isOnline())
        return false;
    EntityBase *entity = getEntity(entityIdx);
    if (!entity)
        return false;
    ApDeviceSensor *sensor = entity->as<ApDeviceSensor>();
    return sensor && sensor->read(value, raw);
}

// private
void ApDevice::nvsNamespace(uint8_t id, char *buffer, size_t len)
{
    snprintf(buffer, len, "apDev_%d", id);
}
