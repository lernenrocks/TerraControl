#include "storage/NvsStorage.h"
#include <Preferences.h>
#include "nvs_flash.h"
#include "common/Logger.h"

namespace
{
    Preferences preferences;
    SemaphoreHandle_t nvsMutex = nullptr;
    char currentNamespace[NvsStorage::NVS_KEY_LEN] = {};

    bool begin(const char *pref_namespace, bool readOnly)
    {
        if (xSemaphoreTake(nvsMutex, portMAX_DELAY) != pdTRUE)
        {
            return false;
        }
        strlcpy(currentNamespace, pref_namespace, sizeof(currentNamespace));
        return preferences.begin(pref_namespace, readOnly);
    }
    void end()
    {
        preferences.end();
        xSemaphoreGive(nvsMutex);
    }

    void logWriteFailure(const char *key)
    {
        char msg[64] = {};
        snprintf(msg, sizeof(msg), "nvs write failed: %s/%s", currentNamespace, key);
        Logger::log(Logger::ErrorLevel::ERROR, msg);
    }
}

namespace NvsStorage
{
    Session::Session(const char *pref_namespace, bool readOnly)
    {
        begin(pref_namespace, readOnly);
    }
    Session::~Session()
    {
        end();
    }
    void init()
    {
        if (nvsMutex == nullptr)
        {
            nvsMutex = xSemaphoreCreateMutex();
        }
    }
    void erase()
    {
        nvs_flash_erase();
        nvs_flash_init();
    }
    bool clearNamespace(){
        bool success = preferences.clear();
        if(!success){
        char msg[64] = {};
        snprintf(msg, sizeof(msg), "could not delete namspace: %s",currentNamespace);
        Logger::log(Logger::ErrorLevel::ERROR, msg);
        }
        return success;
    }
    bool hasKey(const char *key)
    {
        return preferences.isKey(key);
    }
    bool removeKey(const char *key)
    {
        if(!hasKey(key))
            return true;
        bool success = preferences.remove(key);
        if(!success){
                    char msg[64] = {};
        snprintf(msg, sizeof(msg), "nvs remove failed: %s/%s", currentNamespace, key);
        Logger::log(Logger::ErrorLevel::ERROR, msg);
        }
        return success;

    }
    bool writeBool(const char *key, const bool value)
    {
        bool success = preferences.putBool(key, value) > 0; // returns bytes written
        if (!success)
            logWriteFailure(key);
        return success;
    }
    bool writeLong(const char *key, const long value)
    {
        bool success = preferences.putLong(key, value) > 0;
        if (!success)
            logWriteFailure(key);
        return success;
    }
    bool writeString(const char *key, const char *value)
    {
        bool success = preferences.putString(key, value) > 0;
        // putString() returns the string length: 0 for "" as well as for a failure.
        // For an empty value read back instead - with room for the terminator only,
        // getString() returns 1 exactly when "" is stored (an older, longer value does not fit).
        if (!success && value && value[0] == '\0')
        {
            char check[1] = {};
            success = preferences.getString(key, check, sizeof(check)) == 1;
        }
        if (!success)
            logWriteFailure(key);
        return success;
    }
    bool writeFloat(const char *key, const float value)
    {
        bool success = preferences.putFloat(key, value) > 0;
        if (!success)
            logWriteFailure(key);
        return success;
    }
    bool writeInt(const char *key, const int value)
    {
        bool success = preferences.putInt(key, value) > 0;
        if (!success)
            logWriteFailure(key);
        return success;
    }
    bool writeBytes(const char *key, const void *value, size_t len)
    {
        bool success = preferences.putBytes(key, value, len) > 0;
        if (!success)
            logWriteFailure(key);
        return success;
    }

    bool readBool(const char *key, bool &value)
    {
        if (!preferences.isKey(key))
        {
            return false;
        }
        value = preferences.getBool(key);
        return true;
    }
    bool readLong(const char *key, long &value)
    {
        if (!preferences.isKey(key))
        {
            return false;
        }
        value = preferences.getLong(key);
        return true;
    }
    bool readString(const char *key, char *value, size_t len)
    {
        if (!preferences.isKey(key))
        {
            return false;
        }
        return preferences.getString(key, value, len);
    }
    bool readFloat(const char *key, float &value)
    {
        if (!preferences.isKey(key))
        {
            return false;
        }
        value = preferences.getFloat(key);
        return true;
    }
    bool readInt(const char *key, int &value)
    {
        if (!preferences.isKey(key))
        {
            return false;
        }
        value = preferences.getInt(key);
        return true;
    }
    bool readBytes(const char *key, void *value, size_t len)
    {
        if (!preferences.isKey(key))
        {
            return false;
        }
        if (preferences.getBytesLength(key) > len)
        {
            return false; // stored data wouldn't fit - avoid a buffer overrun
        }
        preferences.getBytes(key, value, len);
        return true;
    }
    size_t getFreeEntries(){
        // one page (126 entries) is always kept empty for the garbage collection of the NVS
        nvs_stats_t stats={};
        if(nvs_get_stats(nullptr,&stats)!= ESP_OK)
            return 0;
        return stats.free_entries > 126 ? stats.free_entries - 126 : 0;
    }

}