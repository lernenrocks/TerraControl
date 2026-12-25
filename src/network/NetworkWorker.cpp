#include "network/NetworkWorker.h"
#include "network/WiFiManager.h"
#include "common/Logger.h"
#include <Arduino.h>
#include "devices/ApDevice.h"
#include "devices/ApDeviceRegistry.h"
#include "network/DigestAuth.h"
#include "network/HttpClient.h"
#include "common/SecureUtils.h"
#include <WiFiClient.h>

namespace
{
    constexpr uint32_t WORKER_STACK_BYTES = 14336;
    constexpr UBaseType_t WORKER_PRIORITY = 2;
    constexpr BaseType_t WORKER_CORE = 0;
    constexpr uint32_t CYCLE_PAUSE_MS = 50;

    TaskHandle_t taskHandle = nullptr;

    void processDevice(uint8_t const id)
    {
        ApDeviceRequest requests[MAX_REQUESTS_PER_DEVICE];
        uint8_t count = 0;
        uint8_t mac[MAC_LEN] = {};
        char user[DEVICE_USERNAME_LEN] = {};
        char password[DEVICE_PASSWORD_LEN] = {};
        char statusUri[REQUEST_URI_LEN] = {};
        {
            unsigned long now = millis();
            ApDeviceRegistry::Lock lock;
            ApDevice *device = ApDeviceRegistry::find(lock, id);
            if (device == nullptr)
                return;
            if (!device->getStatusRequest(statusUri, sizeof(statusUri)))
                return;
            count = device->getDueRequests(now, requests, MAX_REQUESTS_PER_DEVICE);
            if (count == 0 && !device->isStatusDue(now))
                return;
            device->getMac(mac, sizeof(mac));
            device->getUsername(user, sizeof(user));
            // return values not checked on purpose: a failed read ends in a failed request (no IP /
            // 401), phase 3 marks the device offline
        }
        bool ok = false;
        bool sent[MAX_REQUESTS_PER_DEVICE] = {};
        char ip[16] = {};
        StaticJsonDocument<6144> doc;
        const bool connected = WiFiManager::resolveIp(mac, ip, sizeof(ip)); // at our access point
        if (connected)
        {
            { // only now: a missing device is looked up every cycle, that must not read the NVS
                ApDeviceRegistry::Lock lock;
                ApDevice *device = ApDeviceRegistry::find(lock, id);
                if (!device)
                    return;
                device->getPassword(password, sizeof(password));
            }
            // Switch requests
            for (uint8_t i = 0; i < count; i++)
            {
                WiFiClient client;
                const int status = DigestAuth::digestAuthRequest(ip, requests[i].uri, user, password, client);
                sent[i] = status == 200; // Http status 200 is ok
                client.stop();
                if (!sent[i]) // success shows up as "relay is on/off", see markSwitchState()
                {
                    char msg[REQUEST_URI_LEN + 32] = {};
                    snprintf(msg, sizeof(msg), "apDev_%u switch %s failed: %d", id, requests[i].uri, status);
                    Logger::log(Logger::ErrorLevel::WARN, msg);
                }
            }
            if (count > 0)
                vTaskDelay(pdMS_TO_TICKS(50));
            // getStatus and cleanup
            WiFiClient client;
            client.setTimeout(TCP_MAX_TIME);// milliseconds since Arduino core 3
            if (DigestAuth::digestAuthRequest(ip, statusUri, user, password, client) == 200)
                ok = !deserializeJson(doc, client); // deserialize true means error.
            client.stop();
        }
        SecureUtils::ensureZero(password, sizeof(password));
        // process response
        bool onlineChanged = false; // logged after the lock is released (logging may block)
        bool onlineNow = false;
        {
            const unsigned long now = millis();
            ApDeviceRegistry::Lock lock;
            ApDevice *device = ApDeviceRegistry::find(lock, id);
            if (!device)
                return;
            const bool wasOnline = device->isOnline();
            if (connected) // OFFLINE_RETRY is for silent devices, a missing one is looked up again in the next cycle
                device->setLastTry(now);
            if (ok)
            {
                device->applyResponse(doc.as<JsonObjectConst>(), now);
                for (uint8_t i = 0; i < count; i++)
                {
                    if (sent[i])
                        device->confirmRequest(requests[i], now);
                }
            }
            else
                device->setOnline(false, now);
            onlineNow = device->isOnline();
            onlineChanged = onlineNow != wasOnline;
        }
        if (onlineChanged) // only the change, not every poll
        {
            char msg[32] = {};
            snprintf(msg, sizeof(msg), "dev %u %s", id, onlineNow ? "online" : "offline");
            Logger::log(onlineNow ? Logger::ErrorLevel::MESSAGE : Logger::ErrorLevel::WARN, msg);
        }
        static bool reported = false;
        if (ok && !reported)
        {
            reported = true;
            char msg[80] = {};
            snprintf(msg, sizeof(msg), "NetworkWorker: json %u of %u bytes, stack left %u bytes",
                     (unsigned)doc.memoryUsage(), (unsigned)doc.capacity(),
                     (unsigned)uxTaskGetStackHighWaterMark(nullptr));
            Logger::log(Logger::ErrorLevel::MESSAGE, msg);
        }
    }

    void task(void *)
    {
        for (;;)
        {
            for (uint8_t id = 0; id < DEVICE_MAX; id++)
            {
                processDevice(id);
            }
            WiFiManager::syncStaConnection();
            vTaskDelay(pdMS_TO_TICKS(CYCLE_PAUSE_MS));
        }
    }
}
namespace NetworkWorker
{
    bool start()
    {
        if (taskHandle != nullptr)
            return false;
        const BaseType_t result = xTaskCreatePinnedToCore(task, "NetworkWorker", WORKER_STACK_BYTES,
                                                          nullptr, WORKER_PRIORITY, &taskHandle, WORKER_CORE);
        if (result != pdPASS)
        {
            Logger::log(Logger::ErrorLevel::ERROR, "NetworkWorker task could not be created");
            taskHandle = nullptr;
            return false;
        }
        return true;
    }
}