#pragma once

/**
 * @brief FreeRTOS task on core 0, the only place with network traffic to the devices.
 *
 * Asks every device in turn whether something is due, sends the switch requests and then one status
 * request for the whole device. Makes no switching decisions. Also keeps the connection to the home
 * router. Never holds the registry lock during a request.
 */
namespace NetworkWorker
{
    /**
     * @brief Creates the task once. Call it after WiFiManager::initWiFi().
     * @return false if it already runs or could not be created
     */
    bool start();
}