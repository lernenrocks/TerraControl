#pragma once
#include <Arduino.h>

/**
 * @brief Connectivity only: own access point (Soft-AP) for the devices and connection to the home
 *        router (STA) at the same time. After initWiFi() only the NetworkWorker calls it.
 */
namespace WiFiManager
{
    /**
     * @brief Starts the Soft-AP with device name and password from System, mode AP+STA.
     * @return false if name or password are not readable or the Soft-AP did not start
     */
    bool initWiFi();

    /**
     * @brief Connects to or disconnects from the home router, following System::isStaMode().
     *        Tries only every 30 s: constant reconnecting would disturb the devices at the Soft-AP.
     */
    void syncStaConnection();
    /**
     * @brief Looks up the current IP of a device by its MAC in the client list of the Soft-AP.
     *        Never cached: call it right before every request.
     * @param mac 6 bytes
     * @param buffer at least IP_LEN
     * @return false if the device is not connected or has no IP yet
     */
    bool resolveIp(const uint8_t *mac, char *buffer, size_t len);

    /**
     * @brief Signal strength of the home router.
     * @param rssi result in dBm
     * @return false if not connected
     */
    bool getRssi(int &rssi);

    /**
     * @brief Own IPv4 address in the home network.
     * @param buffer at least IP_LEN
     * @param len size of the buffer
     * @return false if not connected
     */
    bool getLocalIp(char *buffer, size_t len);

}