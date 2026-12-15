#include "ZXSpectrumROM.h"

constexpr size_t ZX_ROM_SIZE = 16_kB;
constexpr uint8_t OPCODE_DI = 0xF3;

// .rom is shared with other consoles, which come first in the factory's list. A cartridge
// replaces the Spectrum's 16K ROM and starts at reset, so it opens with DI as that ROM does.
error_is_true ZXSpectrumROM::attach()
{
    if (!matchExtension(_path, extensions).has_value())
        RETURN_ERROR_AS_TRUE();

    uint8_t first;
    if (fnio::fread(&first, 1, 1, _fileh) != 1 || first != OPCODE_DI)
        RETURN_ERROR_AS_TRUE();

    // readSize() leaves the file at its start for read()
    RETURN_ERROR_IF(readSize().is_error() || _size != ZX_ROM_SIZE);
}
