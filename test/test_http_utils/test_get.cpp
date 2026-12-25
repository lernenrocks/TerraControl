/**
 * @file test_get.cpp
 * @brief Unit tests for HttpClient::get: status code, and the stream stands at the body afterwards
 */
#include <gtest/gtest.h>
#include <string>
#include "network/HttpClient.h"

namespace
{
    // Plays a prepared response, "connected" until everything is read.
    class FakeServer : public WiFiClient
    {
    public:
        explicit FakeServer(const std::string &response, bool reachable = true)
            : _response(response), _reachable(reachable) {}
        int connect(const char *, uint16_t, int32_t) override { return _reachable ? 1 : 0; }
        int available() override { return _pos < _response.size() ? 1 : 0; }
        int read() override { return _pos < _response.size() ? _response[_pos++] : -1; }
        int connected() override { return _pos < _response.size() ? 1 : 0; }
        std::string unread() const { return _response.substr(_pos); }

    private:
        std::string _response;
        size_t _pos = 0;
        bool _reachable;
    };
}

// A header line that exactly filled the buffer (127 characters) was once taken for the end of the headers.
TEST(Get, StreamStandsAtTheBodyForAnyHeaderLength)
{
    for (size_t length = 3; length < 600; length++)
    {
        FakeServer server("HTTP/1.1 200 OK\r\nX: " + std::string(length - 3, 'a') + "\r\nY: b\r\n\r\n{body}");
        ASSERT_EQ(HttpClient::get("192.168.4.2", "rpc", server), 200) << "header length " << length;
        ASSERT_EQ(server.unread(), "{body}") << "header length " << length;
    }
}

TEST(Get, NoConnection)
{
    FakeServer server("", false);
    EXPECT_EQ(HttpClient::get("192.168.4.2", "rpc", server), -1);
}

TEST(Get, ReturnsTheStatusCode)
{
    FakeServer server("HTTP/1.1 401 Unauthorized\r\n\r\n");
    EXPECT_EQ(HttpClient::get("192.168.4.2", "rpc", server), 401);
}
