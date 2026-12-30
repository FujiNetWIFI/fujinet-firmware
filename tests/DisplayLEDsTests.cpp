#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>

#include "cbm_defines.h"
#include "displayLEDs.h"
#include "led_strip.h"

namespace
{

constexpr int LED_PIN = 4;
constexpr uint8_t LED_COUNT = 5;

// Draws the next frame and returns the position of the only lit LED, or -1
int only_lit_led(DisplayLEDs &leds)
{
    leds.service();
    int lit = -1;
    for (int idx = 0; idx < (int)sentFrame.size(); idx++)
    {
        if (sentFrame[idx] == std::array<uint32_t, 3>{})
            continue;
        if (lit != -1)
            return -1;
        lit = idx;
    }
    return lit;
}

void check_activity_runs(DisplayLEDs &leds)
{
    int previous = only_lit_led(leds);
    for (int frame = 0; frame < 2 * LED_COUNT; frame++)
    {
        CAPTURE(frame);
        int lit = only_lit_led(leds);
        REQUIRE(lit != -1);
        CHECK(std::abs(lit - previous) == 1);
        previous = lit;
    }
}

} // namespace

TEST_CASE("activity goes on after a status that is no error")
{
    DisplayLEDs leds(LED_PIN, LED_COUNT);
    leds.activity();
    leds.status(ST_OK);
    check_activity_runs(leds);
}

TEST_CASE("activity right after idle isn't stopped by it")
{
    DisplayLEDs leds(LED_PIN, LED_COUNT);
    leds.activity();
    leds.service();
    leds.idle();
    leds.activity();
    check_activity_runs(leds);
}

TEST_CASE("an error ends activity, and the idle pattern is back once it is read")
{
    DisplayLEDs leds(LED_PIN, LED_COUNT);
    uint16_t idle_ms = leds.service();
    StripFrame idle_frame = sentFrame;

    leds.activity();
    leds.status(ST_FILE_NOT_FOUND);
    leds.service();
    StripFrame blink = sentFrame;
    CHECK(std::equal(blink.begin() + 1, blink.end(), blink.begin()));
    leds.service();
    CHECK(sentFrame != blink);

    leds.status(ST_OK);
    CHECK(leds.service() == idle_ms);
    CHECK(sentFrame == idle_frame);
}

TEST_CASE("the idle pattern is back once progress reaches 100")
{
    DisplayLEDs leds(LED_PIN, LED_COUNT);
    uint16_t idle_ms = leds.service();
    StripFrame idle_frame = sentFrame;

    leds.progress(50);
    leds.service();
    CHECK(sentFrame != idle_frame);

    leds.progress(100);
    CHECK(leds.service() == idle_ms);
    CHECK(sentFrame == idle_frame);
}

TEST_CASE("activity takes over from a progress bar")
{
    DisplayLEDs leds(LED_PIN, LED_COUNT);
    leds.progress(50);
    leds.service();
    leds.activity();
    check_activity_runs(leds);
}

TEST_CASE("activity set again for every block keeps running")
{
    DisplayLEDs leds(LED_PIN, LED_COUNT);
    leds.activity();
    int previous = only_lit_led(leds);
    for (int block = 0; block < 2 * LED_COUNT; block++)
    {
        CAPTURE(block);
        leds.activity();
        int lit = only_lit_led(leds);
        REQUIRE(lit != -1);
        CHECK(std::abs(lit - previous) == 1);
        previous = lit;
    }
}
