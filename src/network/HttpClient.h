#pragma once
#include <WiFiClient.h>

#define TCP_MAX_TIME 5000UL ///< ms, limit for reading a line or the headers
#define URL_PATH_LEN 128                ///< buffer for a URL path
#define KEY_BUFFER_MAX 64 ///< buffer for a header field name
#define HTTP_HEADER_LINE_MAX 128

/** @brief Minimal HTTP client for GET requests directly on WiFiClient: stack buffers only, no heap. */
namespace HttpClient{
    /**
     * @brief Reads one line from the stream: up to \\n, without \\r, terminated with \\0.
     *        Always consumes the whole line: what does not fit into the buffer is dropped.
     *        Gives up after TCP_MAX_TIME per line.
     * @param client     open connection
     * @param buffer     destination
     * @param bufferSize size of the buffer incl. terminator
     * @return number of characters stored (0 = empty line or nothing received)
     */
    size_t readLine(WiFiClient &client, char *buffer, size_t bufferSize);

    /**
     * @brief Sends a GET request and reads all response headers.
     *        The stream stands at the body afterwards.
     * @param ip         target IP
     * @param uri        path without leading slash (e.g. "rpc/Shelly.GetStatus")
     * @param client     owned by the caller
     * @param authHeader value of the Authorization header, nullptr for none
     * @return HTTP status code; -1 on a connection error, 0 or -1 if no status line was received
     */
    int get(const char *ip, const char *uri, WiFiClient &client, const char *authHeader = nullptr);

    /**
     * @brief Sends a GET request and reads only the status line.
     *        The response headers stay in the stream for the caller.
     * @param ip         target IP
     * @param uri        path without leading slash
     * @param client     owned by the caller
     * @param authHeader value of the Authorization header, nullptr for none
     * @return HTTP status code; -1 on a connection error, 0 or -1 if no status line was received
     */
    int sendGet(const char *ip, const char *uri, WiFiClient &client, const char *authHeader = nullptr);
}