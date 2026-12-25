#include "devices/ApDeviceRelayBase.h"
#include "storage/NvsStorage.h"
#include "common/Logger.h"
#include <Arduino.h>
#include "devices/ApDevice.h"

namespace
{
    // true only for the modes that may be stored - NOT_IN_LIST and any unknown value are not
    bool isStorableMode(RelayMode mode)
    {
        switch (mode)
        {
        case RelayMode::AUTO:
        case RelayMode::FORCED_ON:
        case RelayMode::FORCED_OFF:
            return true;
        case RelayMode::NOT_IN_LIST:
            return false;
        }
        return false; // a value outside the enum, e.g. cast from a number
    }
}
// public
ApDeviceRelayBase::ApDeviceRelayBase(const char *nvsNamespace, uint8_t idx, EntityType type) : EntityBase(nvsNamespace, idx, type) {}

bool ApDeviceRelayBase::load()
{
    if (!EntityBase::load())
        return false;
    char key[NvsStorage::NVS_KEY_LEN] = {};
    nvsKey(CONFIG_KEY_OUTPUT, key, sizeof(key));
    int value = 0;
    {
        NvsStorage::Session session(nvsNamespace(), true);
        if (!NvsStorage::readInt(key, value) || value < 0 || value > UINT8_MAX)
            return false;
    }
    _outputIdx = static_cast<uint8_t>(value);
    loadFailsafe();
    loadMode();
    _minOnSeconds = loadMinSeconds(CONFIG_KEY_MIN_ON, DEFAULT_MIN_ON_SEC);
    _minOffSeconds = loadMinSeconds(CONFIG_KEY_MIN_OFF, DEFAULT_MIN_OFF_SEC);
    return true;
}
bool ApDeviceRelayBase::write(JsonObjectConst data)
{
    if (!data["output"].is<uint8_t>())
        return false;
    const uint8_t outIdx = data["output"];

    if (!EntityBase::write(data))
        return false;
    char key[NvsStorage::NVS_KEY_LEN] = {};
    nvsKey(CONFIG_KEY_OUTPUT, key, sizeof(key));
    {
        NvsStorage::Session session(nvsNamespace(), false);
        NvsStorage::writeInt(key, outIdx);
        _outputIdx = outIdx;
    }
    return true;
}

bool ApDeviceRelayBase::getActualOn() const { return _actualOn; }
bool ApDeviceRelayBase::getDesiredOn() const { return _desiredOn; }
void ApDeviceRelayBase::setDesiredOn(bool on)
{
    if (on != _desiredOn)
        _lastSwitchSent = 0; // new decision: the retry pause of the old one does not apply
    _desiredOn = on;
}

RelayMode ApDeviceRelayBase::getMode() const { return _mode; }
bool ApDeviceRelayBase::setMode(RelayMode mode)
{
    if (!isStorableMode(mode))
    {
        Logger::log(Logger::ErrorLevel::WARN, "relay mode not supported");
        return false;
    }
    char key[NvsStorage::NVS_KEY_LEN] = {};
    nvsKey(CONFIG_KEY_RELAY_MODE, key, sizeof(key));
    NvsStorage::Session session(EntityBase::nvsNamespace(), false);
    if (!NvsStorage::writeInt(key, static_cast<int>(mode)))
        return false;
    _mode = mode;
    return true;
}
uint8_t ApDeviceRelayBase::getOutputIdx() const { return _outputIdx; }
int ApDeviceRelayBase::getFailsafeSeconds() const { return _failsafeSeconds; }
bool ApDeviceRelayBase::setFailsafeSeconds(int seconds)
{
    if (seconds < MIN_FAILSAFE_SEC)
    {
        return false;
    }
    char key[NvsStorage::NVS_KEY_LEN] = {};
    nvsKey(CONFIG_KEY_FAILSAFE_TIMEOUT, key, sizeof(key));
    NvsStorage::Session session(EntityBase::nvsNamespace(), false);
    if (!NvsStorage::writeInt(key, seconds))
        return false;
    _failsafeSeconds = seconds;
    return true;
}
int ApDeviceRelayBase::getMinOnSeconds() const { return _minOnSeconds; }
bool ApDeviceRelayBase::setMinOnSeconds(int seconds)
{
    if (!storeMinSeconds(CONFIG_KEY_MIN_ON, seconds))
        return false;
    _minOnSeconds = seconds;
    return true;
}
int ApDeviceRelayBase::getMinOffSeconds() const { return _minOffSeconds; }
bool ApDeviceRelayBase::setMinOffSeconds(int seconds)
{
    if (!storeMinSeconds(CONFIG_KEY_MIN_OFF, seconds))
        return false;
    _minOffSeconds = seconds;
    return true;
}

unsigned long ApDeviceRelayBase::getLastDecision() const { return _lastDecision; }
void ApDeviceRelayBase::setLastDecision(unsigned long now) { _lastDecision = now; }

unsigned long ApDeviceRelayBase::getLastSwitchSent() const { return _lastSwitchSent; }
void ApDeviceRelayBase::setLastSwitchSent(unsigned long now) { _lastSwitchSent = now; }

bool ApDeviceRelayBase::getDueRequest(unsigned long now, ApDeviceRequest &request) const
{
    if (_lastDecision == 0)
        return false;
    const bool neverSent = _lastSwitchSent == 0;                                                                               // after boot
    const bool fresh = now - _lastDecision <= DECISION_MAX_AGE_MS;                                                             // controller still decides
    const bool pauseOver = neverSent || now - _lastSwitchSent >= RETRY_PAUSE_MS;                                               // do not repeat a failed request at once
    const bool renewDue = neverSent || now - _lastSwitchSent >= static_cast<unsigned long>(getFailsafeSeconds()) * 1000UL / 2; // renew at half of the failsafe time
    request.entityIdx = getIndex();
    if (!_desiredOn) // should be off
    {
        if (_actualOn && pauseOver)
            return buildSwitchRequest(false, request.uri, sizeof(request.uri));
        return false;
    }
    if (!fresh) // should be on, but the controller has stopped deciding
        return false;
    // The plug may have dropped by itself: the worker sees that before the controller's next tick
    if (!_actualOn && _mode == RelayMode::AUTO && !isMinTimeOver(now))
        return false;
    const bool due = _actualOn ? renewDue : pauseOver; // on: renewal due? off: pause over?
    if (due)
        return buildSwitchRequest(true, request.uri, sizeof(request.uri));
    return false;
}
void ApDeviceRelayBase::confirmRequest(unsigned long now)
{
    setLastSwitchSent(now);
}
void *ApDeviceRelayBase::getCapability(Capability c)
{
    if (c == Capability::RELAY)
        return static_cast<ApDeviceRelayBase *>(this);
    return EntityBase::getCapability(c);
}
void ApDeviceRelayBase::markSwitchState(bool on)
{
    if (on == _actualOn)
        return;
    _actualOn = on;
    _lastChange = millis();

    char name[ENTITY_NAME_LEN] = {};
    getName(name, sizeof(name));
    char msg[80] = {};
    snprintf(msg, sizeof(msg), "%s %s: relay is %s", nvsNamespace(), name, on ? "on" : "off");
    Logger::log(Logger::ErrorLevel::MESSAGE, msg);
}

bool ApDeviceRelayBase::isMinTimeOver(unsigned long now) const
{
    if (_lastChange == 0) // never switched since boot
        return true;
    const int minSeconds = _actualOn ? _minOnSeconds : _minOffSeconds;
    return now - _lastChange >= static_cast<unsigned long>(minSeconds) * 1000UL;
}

// private
void ApDeviceRelayBase::loadFailsafe()
{
    _failsafeSeconds = DEFAULT_FAILSAFE_TIMEOUT_SEC;
    char key[NvsStorage::NVS_KEY_LEN] = {};
    nvsKey(CONFIG_KEY_FAILSAFE_TIMEOUT, key, sizeof(key));
    NvsStorage::Session session(EntityBase::nvsNamespace(), true);
    int seconds = 0;
    if (!NvsStorage::readInt(key, seconds))
        return; // not set by the user: default
    if (seconds < MIN_FAILSAFE_SEC)
    {
        // the setter never stores such a value - keep the default as a safeguard
        Logger::log(Logger::ErrorLevel::WARN, "stored failsafe below minimum, default used");
        return;
    }
    _failsafeSeconds = seconds;
}
void ApDeviceRelayBase::loadMode()
{
    char key[NvsStorage::NVS_KEY_LEN] = {};
    nvsKey(CONFIG_KEY_RELAY_MODE, key, sizeof(key));
    int savedMode = static_cast<int>(RelayMode::AUTO); // missing key: default AUTO
    {
        NvsStorage::Session session(EntityBase::nvsNamespace(), true);
        NvsStorage::readInt(key, savedMode);
    }
    const RelayMode mode = static_cast<RelayMode>(savedMode);
    if (isStorableMode(mode))
    {
        _mode = mode;
        return;
    }
    // stored by a firmware that knows more modes - never guess, let the user see it
    _mode = RelayMode::NOT_IN_LIST;
    Logger::log(Logger::ErrorLevel::WARN, "stored relay mode not supported by this firmware");
}

int ApDeviceRelayBase::loadMinSeconds(const char *keyName, int defaultSeconds)
{
    char key[NvsStorage::NVS_KEY_LEN] = {};
    nvsKey(keyName, key, sizeof(key));
    int seconds = 0;
    NvsStorage::Session session(EntityBase::nvsNamespace(), true);
    if (!NvsStorage::readInt(key, seconds))
        return defaultSeconds; // not set by the user
    if (seconds < 0)
    {
        Logger::log(Logger::ErrorLevel::WARN, "stored minimum time invalid, default used");
        return defaultSeconds;
    }
    return seconds;
}
bool ApDeviceRelayBase::storeMinSeconds(const char *keyName, int seconds)
{
    if (seconds < 0) // 0 = no minimum
        return false;
    char key[NvsStorage::NVS_KEY_LEN] = {};
    nvsKey(keyName, key, sizeof(key));
    NvsStorage::Session session(EntityBase::nvsNamespace(), false);
    return NvsStorage::writeInt(key, seconds);
}
