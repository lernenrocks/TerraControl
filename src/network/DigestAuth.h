#pragma once

/**
 * @brief HTTP Digest Authentication (SHA-256), client role, on top of HttpClient.
 *
 * Transport only: knows neither Shelly commands nor MAC addresses. Stack buffers only, no heap.
 */
namespace DigestAuth
{

    /**
     * @brief Sends an authenticated GET request in two steps. The stream stands at the body afterwards.
     *
     * 1. request without credentials, the device answers 401 with realm and nonce
     * 2. request with the computed response hash
     * @warning The first request already carries the full URI: a device without authentication would
     *          execute the command right then.
     * @param ip         target IP
     * @param uri        path without leading slash
     * @param user       user name
     * @param password   plain text, the caller wipes it afterwards (SecureUtils::ensureZero())
     * @param wifiClient owned by the caller
     * @return HTTP status code of the second response, -1 on a connection error or without a challenge
     */
    int digestAuthRequest(const char *ip, const char *uri,
                          const char *user, const char *password, WiFiClient &wifiClient);

}
