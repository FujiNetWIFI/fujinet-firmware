#ifndef IECBUSLINES_H
#define IECBUSLINES_H

// The IEC lines and the clock for a test of IECBusHandler. Stands in for IEChost.h, whose
// lines always read released. Time passes only when the handler looks at a line or the clock.

#include <array>
#include <cstdint>
#include <vector>

#include "global_types.h" // before INPUT is defined, which Windows uses as a type name

#define IECHOST_H

#define INPUT         0x0
#define OUTPUT        0x1
#define LOW           0x0
#define HIGH          0x1
#define FALLING       0x2

constexpr uint8_t PIN_ATN = 0;
constexpr uint8_t PIN_CLK = 1;
constexpr uint8_t PIN_DATA = 2;

struct BusLines
{
    uint32_t now = 1000000;

    // The host pulls a line low or releases it, in so many microseconds.
    void pull_at(uint32_t delay, uint8_t pin, bool is_low)
    {
        _changes.push_back({now + delay, pin, is_low});
    }

    bool device_pulls(uint8_t pin) const { return _device_low[pin]; }

    void set_mode(uint8_t pin, uint8_t mode)
    {
        if (pin < _device_low.size())
            _device_low[pin] = mode == OUTPUT;
    }

    int read(uint8_t pin)
    {
        tick();
        bool is_low = _host_low[pin] || _device_low[pin];
        return is_low ? LOW : HIGH;
    }

    uint32_t tick()
    {
        now++;
        // In the order the host made them
        while (!_changes.empty() && _changes.front().time <= now)
        {
            _host_low[_changes.front().pin] = _changes.front().is_low;
            _changes.erase(_changes.begin());
        }
        return now;
    }

private:
    struct Change
    {
        uint32_t time;
        uint8_t pin;
        bool is_low;
    };

    std::vector<Change> _changes; // of the host, oldest first
    std::array<bool, 3> _host_low{};
    std::array<bool, 3> _device_low{};
};

inline BusLines bus_lines;

#define pinMode(pin, mode)       bus_lines.set_mode(pin, mode)
#define digitalWrite(pin, v)     ((void)(pin), (void)(v)) // the handler only ever writes LOW
#define digitalRead(pin)         bus_lines.read(pin)
#define digitalPinToInterrupt(p) NOT_AN_INTERRUPT
#define attachInterrupt(pin, fcn, mode) ((void)(pin), (void)(fcn), (void)(mode))
#define detachInterrupt(pin)            ((void)(pin))
#define noInterrupts()           ((void)0)
#define interrupts()             ((void)0)
#define micros()                 bus_lines.tick()

#endif // IECBUSLINES_H
