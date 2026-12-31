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

#include <stdint.h>

struct LEDColor
{
    uint8_t red;
    uint8_t green;
    uint8_t blue;
};

// What a board shows of its state. This one shows nothing, for boards without a display.
class Display
{
public:
    virtual ~Display() = default;

    virtual void start() {}

    virtual void idle() {}
    virtual void activity() {}                   // until idle(), progress() or an error status()
    virtual void progress(uint8_t percent) {}    // 100 ends it
    virtual void status(uint8_t code) {}
    virtual void send() {}
    virtual void receive() {}

    virtual void set_speed(uint16_t frame_ms) {} // until the next change of state
    virtual void set_count(uint8_t count) {}
    virtual void set_pixel(int index, LEDColor color) {}
    virtual void set_brightness(uint8_t value) {}
    virtual void set_pixel_brightness(int index, uint8_t value) {}
    virtual void set_all_pixel_brightness(uint8_t value) {}
};

#endif // DISPLAY_H
