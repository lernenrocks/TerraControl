#include "system/System.h"
#include <Arduino.h>
#include "storage/NvsStorage.h"
#include "common/Logger.h"
#include "InitalCredentials.h"

constexpr const uint8_t VERSION_LEN = 16;
constexpr const char SYSTEM_NVS_NAMESPACE[] = "system";
constexpr const char CONFIG_KEY_SYSTEM_DEVICE_NAME[] = "name";
constexpr const char CONFIG_KEY_SYSTEM_DEVICE_PASSWORD[] = "password";
constexpr const char CONFIG_KEY_SYSTEM_H1[] = "h1";
constexpr const char CONFIG_KEY_SYSTEM_STA_MODE[] = "sta";
constexpr const char CONFIG_KEY_SYSTEM_STA_SSID[] = "staSsid";
constexpr const char CONFIG_KEY_SYSTEM_STA_PASSWORD[] = "staPw";
constexpr const char CONFIG_KEY_SYSTEM_NTP_ENABLED[] = "ntp";
constexpr const char CONFIG_KEY_SYSTEM_NTP_SERVER[] = "ntpServer";
constexpr const char CONFIG_KEY_SYSTEM_TIME_ZONE[] = "tz";

namespace
{
    char _version[VERSION_LEN] = {};
    bool isSTA = false;
}

namespace System
{
    bool init(const char *version)
    {
        if (strlen(version) >= VERSION_LEN)
            return false;
        else
        {
            strlcpy(_version, version, sizeof(_version));
        }
        bool hasName;
        bool hasPassword;
        bool hasNtpEnabled;
        bool hasNtpServer;
        bool hasTimeZone;
        {
            NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, true);
            hasName = NvsStorage::hasKey(CONFIG_KEY_SYSTEM_DEVICE_NAME);
            hasPassword = NvsStorage::hasKey(CONFIG_KEY_SYSTEM_DEVICE_PASSWORD);
            hasNtpEnabled = NvsStorage::hasKey(CONFIG_KEY_SYSTEM_NTP_ENABLED);
            hasNtpServer = NvsStorage::hasKey(CONFIG_KEY_SYSTEM_NTP_SERVER);
            hasTimeZone = NvsStorage::hasKey(CONFIG_KEY_SYSTEM_TIME_ZONE);
            if(NvsStorage::hasKey(CONFIG_KEY_SYSTEM_STA_MODE)){
                NvsStorage::readBool(CONFIG_KEY_SYSTEM_STA_MODE,isSTA);
            }
        }
        if (!hasName)
        {
            if (!setDeviceName(DEFAULT_DEVICE_NAME))
                return false;
        }
        if (!hasPassword)
        {
            if (!setDevicePassword(DEFAULT_DEVICE_PASSWORD))
                return false;
        }
        // factory defaults on first boot, written to the NVS like name and password
        if (!hasNtpEnabled && !setNtpEnabled(DEFAULT_NTP_ENABLED))
            return false;
        if (!hasNtpServer && !setNtpServer(DEFAULT_NTP_SERVER))
            return false;
        if (!hasTimeZone && !setTimeZone(DEFAULT_TIME_ZONE))
            return false;
        return true;
    }
    bool getDeviceName(char *buffer, uint8_t len)
    {
        if (len < SYSTEM_DEVICE_NAME_LEN)
        {
            return false;
        }
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, true);
        return NvsStorage::readString(CONFIG_KEY_SYSTEM_DEVICE_NAME, buffer, len);
    }
    bool setDeviceName(const char *name)
    {
        if (strlen(name) >= SYSTEM_DEVICE_NAME_LEN)
            return false;
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, false);
        if (!NvsStorage::writeString(CONFIG_KEY_SYSTEM_DEVICE_NAME, name))
        {
            return false;
        }
        return true;
    }
    bool getDevicePassword(char *buffer, uint8_t len)
    {
        if (len < SYSTEM_DEVICE_PASSWORD_LEN)
        {
            return false;
        }
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, true);
        return NvsStorage::readString(CONFIG_KEY_SYSTEM_DEVICE_PASSWORD, buffer, len);
    }
    bool setDevicePassword(const char *password)
    {
        if (strlen(password) >= SYSTEM_DEVICE_PASSWORD_LEN || strlen(password) < SYSTEM_WIFI_PASSWORD_MIN_LEN)
            return false;
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, false);
        if (!NvsStorage::writeString(CONFIG_KEY_SYSTEM_DEVICE_PASSWORD, password))
        {
            return false;
        }
        return true;
    }

    bool getDevicePasswordH1(char *buffer, uint8_t len)
    {
        if (len < SYSTEM_DEVICE_H1_LEN + 1) //+1 for terminal symbol. Buffer needs 64 chars + terminal
            return false;
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, true);
        return NvsStorage::readString(CONFIG_KEY_SYSTEM_H1, buffer, len);
    }
    bool setDevicePasswordH1(const char *h1)
    {
        if (strlen(h1) != SYSTEM_DEVICE_H1_LEN)
            return false;
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, false);
        if (!NvsStorage::writeString(CONFIG_KEY_SYSTEM_H1, h1))
        {
            return false;
        }
        return true;
    }
    bool getStaSsid(char *buffer, uint8_t len)
    {
        if (len < SYSTEM_STA_SSID_LEN)
        {
            return false;
        }
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, true);
        return NvsStorage::readString(CONFIG_KEY_SYSTEM_STA_SSID, buffer, len);
    }
    bool setStaSsid(const char *ssid)
    {
        if (strlen(ssid) >= SYSTEM_STA_SSID_LEN)
            return false;
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, false);
        if (!NvsStorage::writeString(CONFIG_KEY_SYSTEM_STA_SSID, ssid))
        {
            return false;
        }
        return true;
    }
    bool getStaPassword(char *buffer, uint8_t len)
    {
        if (len < SYSTEM_STA_PASSWORD_LEN)
        {
            return false;
        }
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, true);
        return NvsStorage::readString(CONFIG_KEY_SYSTEM_STA_PASSWORD, buffer, len);
    }
    bool setStaPassword(const char *password)
    {
        if (strlen(password) >= SYSTEM_STA_PASSWORD_LEN || strlen(password) < SYSTEM_WIFI_PASSWORD_MIN_LEN)
            return false;
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, false);
        if (!NvsStorage::writeString(CONFIG_KEY_SYSTEM_STA_PASSWORD, password))
        {
            return false;
        }
        return true;
    }
    bool isStaMode()
    {
        return isSTA;
    }

    bool setStaMode(const bool StaMode)
    {
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, false);
        if (NvsStorage::writeBool(CONFIG_KEY_SYSTEM_STA_MODE, StaMode))
        {
            isSTA = StaMode;
            return true;
        }
        return false;
    }
    bool isNtpEnabled()
    {
        bool enabled = false;
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, true);
        return NvsStorage::readBool(CONFIG_KEY_SYSTEM_NTP_ENABLED, enabled) && enabled;
    }
    bool setNtpEnabled(const bool enabled)
    {
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, false);
        return NvsStorage::writeBool(CONFIG_KEY_SYSTEM_NTP_ENABLED, enabled);
    }
    bool getNtpServer(char *buffer, uint8_t len)
    {
        if (len < SYSTEM_NTP_SERVER_LEN)
            return false;
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, true);
        return NvsStorage::readString(CONFIG_KEY_SYSTEM_NTP_SERVER, buffer, len);
    }
    bool setNtpServer(const char *server)
    {
        const size_t length = strlen(server);
        if (length == 0 || length >= SYSTEM_NTP_SERVER_LEN)
            return false;
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, false);
        return NvsStorage::writeString(CONFIG_KEY_SYSTEM_NTP_SERVER, server);
    }
    bool getTimeZone(char *buffer, uint8_t len)
    {
        if (len < SYSTEM_TIME_ZONE_LEN)
            return false;
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, true);
        return NvsStorage::readString(CONFIG_KEY_SYSTEM_TIME_ZONE, buffer, len);
    }
    bool setTimeZone(const char *tz)
    {
        const size_t length = strlen(tz);
        if (length == 0 || length >= SYSTEM_TIME_ZONE_LEN)
            return false;
        NvsStorage::Session session(SYSTEM_NVS_NAMESPACE, false);
        return NvsStorage::writeString(CONFIG_KEY_SYSTEM_TIME_ZONE, tz);
    }
    const char *getVersion()
    {
        return _version;
    }
}