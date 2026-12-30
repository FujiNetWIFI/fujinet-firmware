#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>

#include "AFPTestServer.h"

extern "C" {
void afp_wait_for_started_loop(void);
int helper_start_loop(void);
int helper_connect_once(int port);
int helper_widest_select(void);
}

// The ESP32's select() fails when it is asked for more than FD_SETSIZE sockets.
TEST_CASE("closed connections do not widen the event loop's select")
{
    int port = 0;
    const int listener = listen_on_loopback(port);

    REQUIRE(helper_start_loop() == 0);
    afp_wait_for_started_loop(); // Returns at once, as the loop already runs.
    int highest_socket = 0;
    for (int count = 0; count < 20; count++)
    {
        const int number = helper_connect_once(port);
        REQUIRE(number >= 0);
        highest_socket = std::max(highest_socket, number);
    }
    CHECK(helper_widest_select() <= highest_socket + 1);
    afp_sock_close(listener);
}
