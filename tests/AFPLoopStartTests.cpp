#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <thread>

extern "C" {
void afp_wait_for_started_loop(void);
int helper_start_loop(void);
}

static std::atomic<int> returned{0};

// In a program of its own, as the loop starts only once per process.
TEST_CASE("every thread that waits for the event loop returns when it starts")
{
    // Detached, so that a thread that is never woken fails the check below.
    for (int count = 0; count < 2; count++)
        std::thread([] {
            afp_wait_for_started_loop();
            returned++;
        }).detach();
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    REQUIRE(returned == 0);

    REQUIRE(helper_start_loop() == 0);
    for (int tries = 0; tries < 250 && returned < 2; tries++)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    CHECK(returned == 2);
}
