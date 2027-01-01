#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "IECBusHandler.h"
#include "IECDevice.h"
#include "IECBusLines.h"

namespace
{

constexpr uint8_t DEVICE = 8;
constexpr uint8_t LISTEN = 0x20 | DEVICE;
constexpr uint8_t TALK = 0x40 | DEVICE;
constexpr uint8_t UNLISTEN = 0x3F;
constexpr uint8_t UNTALK = 0x5F;
constexpr uint8_t DATA_CHANNEL = 0x62;

class TestDevice : public IECDevice
{
public:
    TestDevice() : IECDevice(DEVICE) { device_active = true; }

    bool is_listening = false;
    bool is_talking = false;

    void listen(uint8_t) override { is_listening = true; }
    void unlisten() override { is_listening = false; }
    void talk(uint8_t) override { is_talking = true; }
    void untalk() override { is_talking = false; }
    int8_t canWrite() override { return 1; }
    int8_t canRead() override { return -1; } // nothing to send yet
};

class Bus
{
public:
    Bus()
    {
        bus_lines = BusLines{};
        handler.attachDevice(&device);
        handler.begin();
    }

    TestDevice device;

    // Sends the bytes of a command as the host does, with ATN low.
    void send_command(std::initializer_list<uint8_t> bytes)
    {
        bus_lines.pull_at(0, PIN_ATN, true);
        bus_lines.pull_at(0, PIN_CLK, true);
        bus_lines.pull_at(0, PIN_DATA, false);
        uint32_t time = 1000;
        for (uint8_t byte : bytes)
        {
            bus_lines.pull_at(time, PIN_CLK, false);
            time += 60;
            for (uint8_t mask = 1; mask != 0; mask <<= 1)
            {
                bus_lines.pull_at(time, PIN_CLK, true);
                bus_lines.pull_at(time + 20, PIN_DATA, (byte & mask) == 0);
                bus_lines.pull_at(time + 60, PIN_CLK, false);
                time += 120;
            }
            bus_lines.pull_at(time, PIN_CLK, true);
            bus_lines.pull_at(time, PIN_DATA, false);
            time += 300;
        }
        bus_lines.pull_at(time, PIN_ATN, false);
        if (*bytes.begin() == TALK)
        {
            // The device takes over CLK
            bus_lines.pull_at(time + 50, PIN_DATA, true);
            bus_lines.pull_at(time + 50, PIN_CLK, false);
        }
        run(time + 300);
    }

    // ATN goes low and high again with no address byte in between.
    void pulse_atn(uint32_t length)
    {
        bus_lines.pull_at(0, PIN_ATN, true);
        bus_lines.pull_at(length, PIN_ATN, false);
        run(length + 200);
    }

private:
    IECBusHandler handler{PIN_ATN, PIN_CLK, PIN_DATA};

    void run(uint32_t length)
    {
        uint32_t start = bus_lines.now;
        while (bus_lines.now - start < length)
            handler.task();
    }
};

} // namespace

// Less than the 100us the handler waits before it looks for a command, and more, with CLK
// still held low
constexpr uint32_t PULSE_LENGTHS[] = {50, 500};

TEST_CASE("a listening device releases the lines after ATN went low without a command")
{
    for (uint32_t length : PULSE_LENGTHS)
    {
        CAPTURE(length);
        Bus bus;
        bus.send_command({LISTEN, DATA_CHANNEL});
        REQUIRE(bus.device.is_listening);
        REQUIRE(bus_lines.device_pulls(PIN_DATA));

        bus.pulse_atn(length);
        CHECK_FALSE(bus_lines.device_pulls(PIN_DATA));
        CHECK_FALSE(bus_lines.device_pulls(PIN_CLK));

        bus.send_command({UNLISTEN});
        CHECK_FALSE(bus.device.is_listening);
    }
}

TEST_CASE("a talking device releases the lines after ATN went low without a command")
{
    for (uint32_t length : PULSE_LENGTHS)
    {
        CAPTURE(length);
        Bus bus;
        bus.send_command({TALK, DATA_CHANNEL});
        REQUIRE(bus.device.is_talking);
        REQUIRE(bus_lines.device_pulls(PIN_CLK));

        bus.pulse_atn(length);
        CHECK_FALSE(bus_lines.device_pulls(PIN_DATA));
        CHECK_FALSE(bus_lines.device_pulls(PIN_CLK));

        bus.send_command({UNTALK});
        CHECK_FALSE(bus.device.is_talking);
    }
}
