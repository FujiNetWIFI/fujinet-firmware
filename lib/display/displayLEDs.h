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

#ifndef DISPLAYLEDS_H
#define DISPLAYLEDS_H

#include <mutex>

#include "display.h"

struct led_strip_t;

// Animation on an addressable RGB LED strip, drawn by its own task
class DisplayLEDs : public Display
{
public:
    static constexpr int MAX_COUNT = 255;

    DisplayLEDs(int pin, uint8_t count);

    void start() override;

    // Draws one frame, returns the time to the next one in ms
    uint16_t service();

    void idle() override;
    void activity() override;
    void progress(uint8_t percent) override;
    void status(uint8_t code) override;
    void send() override;
    void receive() override;

    void set_speed(uint16_t frame_ms) override;
    void set_count(uint8_t count) override; // applied by the display task on its next frame
    void set_pixel(int index, LEDColor color) override;
    void set_brightness(uint8_t value) override;
    void set_pixel_brightness(int index, uint8_t value) override;
    void set_all_pixel_brightness(uint8_t value) override;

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

    const int _pin;
    led_strip_t *_strip = nullptr; // only used by the display task

    std::mutex _mutex; // for everything below
    LEDColor _pixels[MAX_COUNT] = {};
    uint8_t _pixelBrightness[MAX_COUNT];
    int _count = 0;
    int _pendingCount;
    Mode _mode = Mode::IDLE;
    Direction _direction = Direction::RIGHT;
    uint16_t _frameMS;
    uint8_t _progress = 100;
    uint8_t _statusCode = 0;
    uint8_t _brightness = 100;
    bool _activity = false;
    bool _blinkOn = false;
    int _activityPixel = 3;

    void resize(int count);
    void draw_frame();
    void show_status();
    void show_progress();
    void show_activity();
    void show_idle();
    void blink();
    void rotate();
    void fill_all(LEDColor color);
    void fill_strip();
};

#endif // DISPLAYLEDS_H
