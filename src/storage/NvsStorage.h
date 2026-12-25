#pragma once
#include <Arduino.h>


/**
 * @brief Access to the NVS, the only store for settings.
 *
 * Every function except init(), erase() and getFreeEntries() works on the namespace of the open
 * Session. Failed writes are logged here, callers only pass the result on.
 * The NVS is for boot, onboarding and setters. Values needed regularly are mirrored in RAM.
 */
namespace NvsStorage
{
    constexpr size_t NVS_KEY_LEN = 16; ///< max size of key or namespace name

    /** @brief Creates the mutex. Boot only, before anything else uses the NVS. */
    void init();
    /** @brief Deletes the whole NVS partition: all settings and devices. */
    void erase();

    /** @brief Deletes all keys in the namespace of the open Session. */
    bool clearNamespace();
    bool hasKey(const char *key);

    /** @brief Deletes a key. A missing key counts as success. */
    bool removeKey(const char *key);

    bool writeBool(const char *key, const bool value);
    bool writeLong(const char *key, const long value);
    bool writeString(const char *key, const char *value);
    bool writeFloat(const char *key, const float value);
    bool writeInt(const char *key, const int value);
    bool writeBytes(const char *key, const void *value, size_t len);

    /**
     * @name Reading
     * All read functions change the target only if a value was actually read: a missing key
     * or a stored value that does not fit returns false and leaves the target untouched.
     * So a caller can set its default first and read optional values without a hasKey() check.
     * @{
     */
    bool readBool(const char *key, bool &value);
    bool readLong(const char *key, long &value);
    bool readString(const char *key, char *value, size_t len);
    bool readFloat(const char *key, float &value);
    bool readInt(const char *key, int &value);
    bool readBytes(const char *key, void *value, size_t len);
    /** @} */

    /** @brief Usable free entries, without the page the NVS always keeps empty. */
    size_t getFreeEntries();

    /**
     * @brief Opens a namespace and holds the NVS mutex as long as the object lives.
     * @note Never nest two sessions, the mutex is not recursive (deadlock). Give it a name, see
     *       ApDeviceRegistry::Lock. With both: registry Lock first, Session second.
     */
    class Session
    {
    public:
        Session(const char *pref_namespace, bool readOnly);
        ~Session();
        Session(const Session &) = delete;
        Session &operator=(const Session &) = delete;
    };

}