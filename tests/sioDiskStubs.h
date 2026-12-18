#ifndef SIODISKSTUBS_H
#define SIODISKSTUBS_H

#include <cstdint>
#include <optional>
#include <vector>

// What the SIO stubs record of a switch to high speed.
struct HighSpeedLog
{
    int indexRequests = 0; // sio_high_speed() calls
    int baudToggles = 0;

    void reset() { *this = HighSpeedLog(); }
};

extern HighSpeedLog high_speed;

// The PicoBoot image load_firmware() hands out; nullopt when the file is missing.
extern std::optional<std::vector<uint8_t>> xex_bootloader;

#endif // SIODISKSTUBS_H
