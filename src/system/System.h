#pragma once
#include <Arduino.h>

constexpr const uint8_t SYSTEM_DEVICE_NAME_LEN=32;
constexpr const uint8_t SYSTEM_DEVICE_H1_LEN=64;
constexpr const uint8_t SYSTEM_DEVICE_PASSWORD_LEN=64;
constexpr const uint8_t SYSTEM_STA_SSID_LEN=33; ///< max SSID 32 chars (IEEE 802.11) + terminator
constexpr const uint8_t SYSTEM_STA_PASSWORD_LEN=64;
constexpr const uint8_t SYSTEM_WIFI_PASSWORD_MIN_LEN=8; ///< WPA2 minimum, shared by AP and STA password
constexpr const uint8_t SYSTEM_NTP_SERVER_LEN=64;  ///< host name or IP incl. terminator
constexpr const uint8_t SYSTEM_TIME_ZONE_LEN=64;   ///< POSIX TZ text incl. terminator




/**
 * @brief Settings of the MainUnit itself: name, passwords, router access, NTP and time zone.
 *
 * Text getters read from the NVS into the caller's buffer and need the matching SYSTEM_..._LEN.
 * Wipe a buffer that held a password afterwards: SecureUtils::ensureZero().
 * Setters return false for an invalid length or a failed write.
 */
namespace System
{
    /**
     * @brief Stores the version and writes the factory defaults for everything missing in the NVS.
     *        Boot only, after NvsStorage::init().
     */
    bool init(const char *version);
    /**
     * @brief Name of the MainUnit, also the SSID of the Soft-AP.
     * @warning Changing it disconnects all devices, they have to be onboarded again.
     */
    bool getDeviceName(char * buffer, uint8_t len);
    bool setDeviceName(const char *name);
    /** @brief Password of the Soft-AP. */
    bool getDevicePassword(char *buffer, uint8_t len);
    bool setDevicePassword(const char *passwort);
    /** @brief SHA-256 "ha1" for Digest Auth in the server role. The buffer needs SYSTEM_DEVICE_H1_LEN + 1. */
    bool getDevicePasswordH1(char *buffer, uint8_t len);
    bool setDevicePasswordH1(const char *h1);
    bool getStaSsid(char *buffer, uint8_t len);
    bool setStaSsid(const char *ssid);
    bool getStaPassword(char *buffer, uint8_t len);
    bool setStaPassword(const char *password);
    /** @brief true: connect to the home router. Mirrored in RAM. */
    bool isStaMode();
    bool setStaMode(const bool);
    /**
     * @brief NTP and time zone are read only at boot (or right after a change) and therefore have no
     *        RAM mirror. false if not readable.
     */
    bool isNtpEnabled();
    bool setNtpEnabled(const bool enabled);
    bool getNtpServer(char *buffer, uint8_t len);
    bool setNtpServer(const char *server); ///< rejects empty or too long
    bool getTimeZone(char *buffer, uint8_t len);
    bool setTimeZone(const char *tz);      ///< rejects empty or too long; the content is not checked
    const char *getVersion();
}