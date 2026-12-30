// Meatloaf - A Commodore 64/128 multi-device emulator
// https://github.com/idolpx/meatloaf
// Copyright(C) 2020 James Johnston
//
// Meatloaf is free software : you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Meatloaf is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with Meatloaf. If not, see <http://www.gnu.org/licenses/>.

#ifndef DISPLAY_H
#define DISPLAY_H

#include <atomic>
#include <mutex>
#include <stdint.h>

struct led_strip_t;

struct CRGB
{
    uint8_t red;
    uint8_t green;
    uint8_t blue;
};

class DisplayLEDs
{
public:
    static constexpr int MAX_COUNT = 255;

    // Set by the devices, read by the display task
    volatile uint16_t speed = 300; // ms between frames
    volatile uint8_t progress = 100;
    volatile bool activity = false;

    DisplayLEDs();

    void start();
    void service();

    void idle() { _mode = Mode::IDLE; }
    void send() { _direction = Direction::LEFT; _mode = Mode::ROTATE; }
    void receive() { _direction = Direction::RIGHT; _mode = Mode::ROTATE; }
    void status(uint8_t code) { _statusCode = code; _mode = Mode::STATUS; }

    // Applied by the display task on its next pass
    void set_count(uint8_t count) { _pendingCount = count; }

    void set_pixel(int index, CRGB color);
    void set_brightness(uint8_t value) { _brightness = value; }
    void set_pixel_brightness(int index, uint8_t value);
    void set_all_pixel_brightness(uint8_t value);

private:
    enum class Mode : uint8_t
    {
        IDLE,
        ROTATE,
        STATUS,
    };

    enum class Direction : uint8_t
    {
        LEFT,
        RIGHT,
    };

    std::mutex _pixelMutex;
    CRGB _pixels[MAX_COUNT] = {};
    uint8_t _pixelBrightness[MAX_COUNT];
    int _count = 0;
    led_strip_t *_strip = nullptr;

    std::atomic<int> _pendingCount = -1;
    volatile Mode _mode = Mode::IDLE;
    volatile Direction _direction = Direction::RIGHT;
    volatile uint8_t _statusCode = 0;
    volatile uint8_t _brightness = 100;
    int _activityPixel = 3;
    bool _blinkOn = false;

    void resize(int count);
    void show_status();
    void show_progress();
    void show_activity();
    void show_idle();
    void blink();
    void rotate();
    void fill_all(CRGB color);
    void update();
};

extern DisplayLEDs LEDS;

#endif // DISPLAY_H
