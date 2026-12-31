// Meatloaf - A Commodore 64/128 multi-device emulator
// https://github.com/idolpx/meatloaf
// Copyright(C) 2022 James Johnston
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

#include "displayLEDs.h"

#include <algorithm>
#include <iterator>
#include <driver/gpio.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <led_strip.h>

#include "cbm_defines.h"
#include "debug.h"

#define DISPLAY_STACKSIZE 4096
#define DISPLAY_PRIORITY 4
#define DISPLAY_CPUAFFINITY 0 // the bus runs on CPU1

static constexpr uint16_t IDLE_FRAME_MS = 1000;
static constexpr uint16_t ACTIVITY_FRAME_MS = 100;
static constexpr uint16_t PROGRESS_FRAME_MS = 25;
static constexpr uint16_t BLINK_FRAME_MS = 100;

static constexpr LEDColor BLACK = {0, 0, 0};
static constexpr LEDColor GREEN = {0, 100, 0};
static constexpr LEDColor BRIGHT_GREEN = {0, 200, 0};
static constexpr LEDColor WHITE = {200, 200, 200};
static constexpr LEDColor ERROR_RED = {20, 0, 0};

static constexpr LEDColor IDLE_PIXELS[] = {
    {87, 145, 178}, // blue
    {128, 178, 58}, // green
    {178, 168, 58}, // yellow
    {178, 102, 51}, // orange
    {178, 61, 53},  // red
};

static void display_task(void *arg)
{
    DisplayLEDs *leds = static_cast<DisplayLEDs *>(arg);
    while (true)
    {
        uint16_t frame_ms = leds->service();
        // A delay of 0 ticks would starve the tasks below this one
        vTaskDelay(std::max<TickType_t>(frame_ms / portTICK_PERIOD_MS, 1));
    }
}

static bool is_success_code(uint8_t code)
{
    switch (code)
    {
    case ST_OK:
    case ST_SCRATCHED:
    case ST_PARTITION_SELECTED:
    case ST_DOSVERSION:
        return true;
    default:
        return false;
    }
}

static uint8_t scale_channel(uint8_t value, uint8_t brightness)
{
    return (value * brightness + 127) / 255;
}

DisplayLEDs::DisplayLEDs(int pin, uint8_t count)
    : _pin(pin), _pendingCount(count), _frameMS(IDLE_FRAME_MS)
{
    std::fill_n(_pixelBrightness, MAX_COUNT, 255);
}

void DisplayLEDs::start()
{
    if (_pin == GPIO_NUM_NC)
        return;

    if (xTaskCreatePinnedToCore(display_task, "display_rgb", DISPLAY_STACKSIZE, this,
                                DISPLAY_PRIORITY, nullptr, DISPLAY_CPUAFFINITY) != pdPASS)
        Debug_printv("Could not start display task!");
}

// The setters below change the state at once and not on the next frame, so that a state set
// right after another one is the one that stays.

void DisplayLEDs::idle()
{
    std::lock_guard<std::mutex> lock(_mutex);
    _mode = Mode::IDLE;
    _activity = false;
    _progress = 100;
    _frameMS = IDLE_FRAME_MS;
}

void DisplayLEDs::activity()
{
    std::lock_guard<std::mutex> lock(_mutex);
    _activity = true;
    _progress = 100;
    _frameMS = ACTIVITY_FRAME_MS;
}

void DisplayLEDs::progress(uint8_t percent)
{
    std::lock_guard<std::mutex> lock(_mutex);
    if (percent < 100)
        _frameMS = PROGRESS_FRAME_MS;
    else if (_progress < 100 || _activity)
    {
        _mode = Mode::IDLE;
        _frameMS = IDLE_FRAME_MS;
    }
    _activity = false;
    _progress = percent;
}

void DisplayLEDs::status(uint8_t code)
{
    std::lock_guard<std::mutex> lock(_mutex);
    _mode = Mode::STATUS;
    _statusCode = code;
    if (is_success_code(code))
    {
        if (!_activity && _progress == 100)
            _frameMS = IDLE_FRAME_MS;
        return;
    }

    _activity = false;
    _frameMS = BLINK_FRAME_MS;
}

void DisplayLEDs::send()
{
    std::lock_guard<std::mutex> lock(_mutex);
    _mode = Mode::ROTATE;
    _direction = Direction::LEFT;
}

void DisplayLEDs::receive()
{
    std::lock_guard<std::mutex> lock(_mutex);
    _mode = Mode::ROTATE;
    _direction = Direction::RIGHT;
}

void DisplayLEDs::set_speed(uint16_t frame_ms)
{
    std::lock_guard<std::mutex> lock(_mutex);
    _frameMS = frame_ms;
}

void DisplayLEDs::set_count(uint8_t count)
{
    std::lock_guard<std::mutex> lock(_mutex);
    _pendingCount = count;
}

uint16_t DisplayLEDs::service()
{
    uint16_t frame_ms;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        if (_pendingCount >= 0)
            resize(_pendingCount);
        _pendingCount = -1;

        draw_frame();
        fill_strip();
        frame_ms = _frameMS;
    }

    // Takes a while, so it is done without the lock the bus may be waiting for
    if (_strip != nullptr)
        led_strip_refresh(_strip);
    return frame_ms;
}

void DisplayLEDs::draw_frame()
{
    switch (_mode)
    {
    case Mode::IDLE:
        _mode = Mode::ROTATE;
        _direction = Direction::LEFT;
        show_idle();
        break;
    case Mode::ROTATE:
        rotate();
        break;
    case Mode::STATUS:
        show_status();
        break;
    }

    if (_progress < 100)
        show_progress();
    else if (_activity)
        show_activity();
}

// Runs on the display task, so the RMT interrupt is serviced by its CPU and not the bus's
void DisplayLEDs::resize(int count)
{
    if (_strip != nullptr)
    {
        led_strip_del(_strip);
        _strip = nullptr;
    }

    _count = 0;
    if (count == 0)
        return;

    led_strip_config_t stripConfig = {};
    stripConfig.strip_gpio_num = _pin;
    stripConfig.max_leds = static_cast<uint32_t>(count);
    stripConfig.led_model = LED_MODEL_WS2812;
    stripConfig.color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB;

    led_strip_rmt_config_t rmtConfig = {};
    rmtConfig.clk_src = RMT_CLK_SRC_DEFAULT;
    rmtConfig.resolution_hz = 10 * 1000 * 1000;

    esp_err_t err = led_strip_new_rmt_device(&stripConfig, &rmtConfig, &_strip);
    if (err != ESP_OK)
    {
        Debug_printv("led_strip_new_rmt_device failed: %s", esp_err_to_name(err));
        _strip = nullptr;
        return;
    }

    _count = count;
    fill_all(BLACK);
    _mode = Mode::IDLE;
}

void DisplayLEDs::set_pixel(int index, LEDColor color)
{
    std::lock_guard<std::mutex> lock(_mutex);
    if (index >= 0 && index < _count)
        _pixels[index] = color;
}

void DisplayLEDs::set_brightness(uint8_t value)
{
    std::lock_guard<std::mutex> lock(_mutex);
    _brightness = value;
}

void DisplayLEDs::set_pixel_brightness(int index, uint8_t value)
{
    std::lock_guard<std::mutex> lock(_mutex);
    if (index >= 0 && index < _count)
        _pixelBrightness[index] = value;
}

void DisplayLEDs::set_all_pixel_brightness(uint8_t value)
{
    std::lock_guard<std::mutex> lock(_mutex);
    std::fill_n(_pixelBrightness, MAX_COUNT, value);
}

void DisplayLEDs::fill_all(LEDColor color)
{
    std::fill_n(_pixels, _count, color);
}

void DisplayLEDs::show_idle()
{
    fill_all(BLACK);
    std::copy_n(IDLE_PIXELS, std::min<int>(_count, std::size(IDLE_PIXELS)), _pixels);
}

void DisplayLEDs::show_status()
{
    if (is_success_code(_statusCode))
    {
        _mode = Mode::ROTATE;
        show_idle();
    }
    else if (_statusCode == ST_DISPLAY_OFF)
        fill_all(BLACK);
    else
        blink();
}

void DisplayLEDs::show_activity()
{
    if (_count == 0)
        return;

    _activityPixel = std::clamp(_activityPixel, 0, _count - 1);
    fill_all(BLACK);
    _pixels[_activityPixel] = GREEN;

    if (_activityPixel == 0)
        _direction = Direction::RIGHT;
    else if (_activityPixel == _count - 1)
        _direction = Direction::LEFT;
    _activityPixel += (_direction == Direction::RIGHT) ? 1 : -1;
}

void DisplayLEDs::show_progress()
{
    if (_count == 0)
        return;

    int lit = std::min(_count * _progress / 100, _count - 1);
    fill_all(BLACK);
    std::fill_n(_pixels, lit, GREEN);

    _blinkOn = !_blinkOn;
    _pixels[lit] = _blinkOn ? WHITE : BRIGHT_GREEN;
}

void DisplayLEDs::blink()
{
    _blinkOn = !_blinkOn;
    fill_all(_blinkOn ? ERROR_RED : BLACK);
}

void DisplayLEDs::rotate()
{
    if (_count < 2)
        return;

    LEDColor *last = _pixels + _count;
    if (_direction == Direction::LEFT)
        std::rotate(_pixels, _pixels + 1, last);
    else
        std::rotate(_pixels, last - 1, last);
}

void DisplayLEDs::fill_strip()
{
    if (_strip == nullptr)
        return;

    for (int idx = 0; idx < _count; idx++)
    {
        uint8_t level = scale_channel(_pixelBrightness[idx], _brightness);
        led_strip_set_pixel(_strip, idx, scale_channel(_pixels[idx].red, level),
                            scale_channel(_pixels[idx].green, level),
                            scale_channel(_pixels[idx].blue, level));
    }
}
