#ifndef SIODISKSTUBS_H
#define SIODISKSTUBS_H

#include <cstdint>
#include <optional>
#include <vector>

// The PicoBoot image load_firmware() hands out; nullopt when the file is missing.
extern std::optional<std::vector<uint8_t>> xex_bootloader;

#endif // SIODISKSTUBS_H
