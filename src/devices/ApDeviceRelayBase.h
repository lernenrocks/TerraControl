#pragma once

#include "devices/EntityBase.h"
#include <atomic>

constexpr const int DEFAULT_FAILSAFE_TIMEOUT_SEC = 300;
constexpr const int MIN_FAILSAFE_SEC = 30;
constexpr const char CONFIG_KEY_FAILSAFE_TIMEOUT[] = "failsafe";
static_assert(sizeof(CONFIG_KEY_FAILSAFE_TIMEOUT) - 1 <= ENTITY_KEY_NAME_MAX, "entity key name too long");
constexpr const char CONFIG_KEY_OUTPUT[] = "output";
static_assert(sizeof(CONFIG_KEY_OUTPUT) - 1 <= ENTITY_KEY_NAME_MAX, "entity key name too long");
constexpr const char CONFIG_KEY_RELAY_MODE[] = "mode";
static_assert(sizeof(CONFIG_KEY_RELAY_MODE) - 1 <= ENTITY_KEY_NAME_MAX, "entity key name too long");
constexpr char CONFIG_KEY_MIN_ON[] = "minOn";
static_assert(sizeof(CONFIG_KEY_MIN_ON) - 1 <= ENTITY_KEY_NAME_MAX, "entity key name too long");
constexpr char CONFIG_KEY_MIN_OFF[] = "minOff";
static_assert(sizeof(CONFIG_KEY_MIN_OFF) - 1 <= ENTITY_KEY_NAME_MAX, "entity key name too long");
constexpr int DEFAULT_MIN_ON_SEC = 0;   // switching off is never delayed unless the user wants it
constexpr int DEFAULT_MIN_OFF_SEC = 60; // protects the relay from rapid switching
constexpr const unsigned long RETRY_PAUSE_MS = 10000;
constexpr const unsigned long DECISION_MAX_AGE_MS = 10000;

/**
 * @brief who decides the relay state: the switching rule (AUTO) or the user (FORCED_*)
 * @note the values are stored in the NVS - never renumber or reuse one.
 */
enum class RelayMode
{
    AUTO = 0,
    FORCED_ON = 1,
    FORCED_OFF = 2,
    // RAM-only, never written: the NVS holds a mode this firmware does not know (e.g. after a
    // firmware rollback). The GUI reports it, setMode() refuses it as a new value.
    NOT_IN_LIST = 255
};

constexpr const char *relayModeToString(RelayMode mode)
{
    switch (mode)
    {
    case RelayMode::AUTO:
        return "AUTO";
    case RelayMode::FORCED_ON:
        return "FORCED_ON";
    case RelayMode::FORCED_OFF:
        return "FORCED_OFF";
    case RelayMode::NOT_IN_LIST:
        return "NOT_IN_LIST";
    }
    return "unknown";
}

// Base for every switchable entity (relay output), regardless of manufacturer.
// Adds the Controller's decision surface (desiredOn, mode) and the confirmed device
// state (actualOn) on top of the generic EntityBase, so the Controller can reach any
// relay type through an ApDeviceRelayBase* without knowing the concrete manufacturer class.
// desiredOn/actualOn live only in RAM and reset to false on every boot. The mode is
// stored in the NVS, so a FORCED_ON set by the user survives a restart.
class ApDeviceRelayBase : public EntityBase
{
public:
    virtual ~ApDeviceRelayBase() = default;

    virtual bool buildSwitchRequest(bool on, char *buffer, size_t len) const = 0;

    static constexpr Capability CAPABILITY = Capability::RELAY;
    
    bool getActualOn() const;
    bool getDesiredOn() const;
    void setDesiredOn(bool on);

    RelayMode getMode() const;
    bool setMode(RelayMode mode);

    int getFailsafeSeconds() const;
    bool setFailsafeSeconds(int seconds);

    int getMinOnSeconds() const;
    bool setMinOnSeconds(int seconds);
    int getMinOffSeconds()const;
    bool setMinOffSeconds(int seconds);

    uint8_t getOutputIdx() const;

    unsigned long getLastDecision() const;
    void setLastDecision(unsigned long now);
    bool isMinTimeOver(unsigned long now) const;

    unsigned long getLastSwitchSent() const;
    void setLastSwitchSent(unsigned long now);

    bool getDueRequest(unsigned long now, ApDeviceRequest &request) const override;
    void confirmRequest(unsigned long now) override;

protected:
    ApDeviceRelayBase(const char *nvsNamespace, uint8_t idx, EntityType type);
    bool load() override;
    bool write(JsonObjectConst data) override;
    void *getCapability(Capability c) override;
    void markSwitchState(bool on);// set by the concrete class's applyResponse()
private:
    void loadFailsafe();
    void loadMode();
    int loadMinSeconds(const char *keyName, int defaultSeconds);
    bool storeMinSeconds(const char *keyName, int seconds);
    std::atomic<bool> _desiredOn{false};
    std::atomic<RelayMode> _mode{RelayMode::AUTO};
    std::atomic<int> _failsafeSeconds{DEFAULT_FAILSAFE_TIMEOUT_SEC};
    std::atomic<int> _minOnSeconds{DEFAULT_MIN_ON_SEC};
    std::atomic<int> _minOffSeconds{DEFAULT_MIN_OFF_SEC};
    uint8_t _outputIdx = 0;

    std::atomic<unsigned long> _lastDecision{0};
    std::atomic<unsigned long> _lastSwitchSent{0};
    std::atomic<unsigned long> _lastChange{0};
    std::atomic<bool> _actualOn{false}; 
};
