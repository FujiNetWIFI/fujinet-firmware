#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <arpa/inet.h>
#include <cstring>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

extern "C" {
int helper_start_loop(void);
int helper_connect_once(int port);
int helper_widest_select(void);
}

// The ESP32's select() fails when it is asked for more than FD_SETSIZE sockets.
TEST_CASE("closed connections do not widen the event loop's select")
{
    static constexpr int CONNECTIONS = 20;

    const int listener = socket(AF_INET, SOCK_STREAM, 0);
    REQUIRE(listener >= 0);
    sockaddr_in address;
    std::memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof(address);
    REQUIRE(bind(listener, reinterpret_cast<sockaddr *>(&address), sizeof(address)) == 0);
    REQUIRE(listen(listener, CONNECTIONS) == 0);
    REQUIRE(getsockname(listener, reinterpret_cast<sockaddr *>(&address), &size) == 0);

    REQUIRE(helper_start_loop() == 0);
    int highest_socket = 0;
    for (int count = 0; count < CONNECTIONS; count++)
    {
        const int number = helper_connect_once(ntohs(address.sin_port));
        REQUIRE(number >= 0);
        highest_socket = std::max(highest_socket, number);
    }
    CHECK(helper_widest_select() <= highest_socket + 1);
    close(listener);
}
