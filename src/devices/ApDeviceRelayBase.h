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
constexpr int DEFAULT_MIN_ON_SEC = 0;   ///< switching off is never delayed unless the user wants it
constexpr int DEFAULT_MIN_OFF_SEC = 60; ///< protects the relay from rapid switching
constexpr const unsigned long RETRY_PAUSE_MS = 10000;      ///< between two attempts for the same decision
constexpr const unsigned long DECISION_MAX_AGE_MS = 10000; ///< older: no switching on, no renewal

/**
 * @brief Who decides the relay state: the schedule (AUTO) or the user (FORCED_*).
 * @note The values are stored in the NVS - never renumber or reuse one.
 */
enum class RelayMode
{
    AUTO = 0,
    FORCED_ON = 1,
    FORCED_OFF = 2,
    /**
     * @brief RAM-only, never written: the NVS holds a mode this firmware does not know (e.g. after a
     * firmware rollback). The GUI reports it, setMode() refuses it as a new value.
     */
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

/**
 * @brief Base for every switchable output, regardless of the manufacturer.
 *
 * Holds the wish (desiredOn, written by the Controller) and the reported state (actualOn, written
 * by the NetworkWorker through applyResponse()) and derives the due switch request from both.
 * There is no command queue: only the latest wish counts.
 * Both live only in RAM and are false after every boot; the mode is stored in the NVS, so a
 * FORCED_ON set by the user survives a restart.
 *
 * A concrete class adds buildSwitchRequest() and applyResponse(). Only products that drop by
 * themselves after a time, without any network, may be supported (Shelly: toggle_after).
 */
class ApDeviceRelayBase : public EntityBase
{
public:
    virtual ~ApDeviceRelayBase() = default;

    /**
     * @brief Writes the switch request of this product. "On" must carry the failsafe time, after which
     *        the relay drops by itself.
     */
    virtual bool buildSwitchRequest(bool on, char *buffer, size_t len) const = 0;

    static constexpr Capability CAPABILITY = Capability::RELAY;
    
    /** @brief State reported by the device. */
    bool getActualOn() const;
    /** @brief State the Controller wants. */
    bool getDesiredOn() const;
    /** @brief Only the Controller calls this. A change skips the retry pause of the old decision. */
    void setDesiredOn(bool on);

    /** @brief Mode set by the user, kept in the NVS across a restart. */
    RelayMode getMode() const;
    bool setMode(RelayMode mode);

    /** @brief After this time the relay drops by itself unless it is renewed (every half of it). */
    int getFailsafeSeconds() const;
    /** @brief Rejects values below MIN_FAILSAFE_SEC. */
    bool setFailsafeSeconds(int seconds);

    /** @brief Minimum on and off times in seconds, 0 = none. Only for AUTO, manual switching never waits. */
    int getMinOnSeconds() const;
    bool setMinOnSeconds(int seconds);
    int getMinOffSeconds()const;
    bool setMinOffSeconds(int seconds);

    /** @brief Output number of the product (Shelly: id), not the entity position. */
    uint8_t getOutputIdx() const;

    /** @brief Last valid decision of the Controller, 0: none since boot - then nothing is switched. */
    unsigned long getLastDecision() const;
    void setLastDecision(unsigned long now);
    /** @brief true if the minimum time since the last reported change is over (or none was seen since boot). */
    bool isMinTimeOver(unsigned long now) const;

    /** @brief Last successful switch request, 0: none for the current decision. */
    unsigned long getLastSwitchSent() const;
    void setLastSwitchSent(unsigned long now);

    /**
     * @brief Compares wish and reported state. The rules:
     * - no decision since boot: nothing
     * - should be off, is on: switch off, always allowed (safe direction)
     * - should be on, is off: switch on, only with a recent decision and, in AUTO, after the minimum
     *   off time
     * - should be on, is on: renew after half the failsafe time, only with a recent decision
     */
    bool getDueRequest(unsigned long now, ApDeviceRequest &request) const override;
    void confirmRequest(unsigned long now) override;

protected:
    ApDeviceRelayBase(const char *nvsNamespace, uint8_t idx, EntityType type);
    bool load() override;
    bool write(JsonObjectConst data) override;
    void *getCapability(Capability c) override;
    void markSwitchState(bool on); ///< reported state, set by the concrete class's applyResponse()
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
