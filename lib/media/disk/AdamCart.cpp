#include "AdamCart.h"

#include <algorithm>

namespace
{
constexpr uint32_t cartridgeWindow = 32_kB;
constexpr uint32_t bootBlocks = 2;
constexpr uint16_t blockSizeBytes = 1_kB;

// Sean Myers' AdamNet Drive Emulator bootstrap. Load the second block at
// $2000, then read the cartridge window, map OS7 and start the BIOS.
constexpr uint8_t bootBlock0[] = {
    0x3a, 0x6f, 0xfd, 0x01, 0x00, 0x00, 0x11, 0x01, 0x00, 0x21, 0x00, 0x20,
    0xcd, 0xf3, 0xfc, 0xc3, 0x00, 0x20
};
constexpr uint8_t bootBlock1[] = {
    0x11, 0x02, 0x00, 0x21, 0x00, 0x40, 0x3a, 0x6f, 0xfd, 0x01, 0x00, 0x00,
    0xcd, 0xf3, 0xfc, 0x3e, 0x21, 0xbb, 0xca, 0x1d, 0x20, 0x01, 0x00, 0x04,
    0x09, 0x13, 0xc3, 0x06, 0x20, 0x21, 0x00, 0x21, 0xcd, 0x7b, 0xfc, 0xcd,
    0x8a, 0xfc, 0x3e, 0x03, 0xcd, 0x14, 0xfd, 0x21, 0xff, 0xbf, 0x11, 0xff,
    0xff, 0x01, 0x00, 0x80, 0xed, 0xb8, 0xc3, 0x00, 0x00
};
} // namespace

error_is_true AdamCart::attach()
{
    uint8_t header[2];
    if (!matchExtension(_path, extensions).has_value() || readSize().is_error() ||
        _size < sizeof(header) || _size > cartridgeWindow ||
        fnio::fread(header, 1, sizeof(header), _fileh) != sizeof(header))
        RETURN_ERROR_AS_TRUE();

    if ((header[0] == 0xaa && header[1] == 0x55) ||
        (header[0] == 0x55 && header[1] == 0xaa))
        RETURN_SUCCESS_AS_FALSE();

    RETURN_ERROR_AS_TRUE();
}

uint32_t AdamCart::blockCount() const
{
    return bootBlocks + cartridgeWindow / blockSizeBytes;
}

uint16_t AdamCart::blockSize(uint32_t block) const
{
    return block < blockCount() ? blockSizeBytes : 0;
}

error_is_true AdamCart::readBlock(uint32_t block, ByteBuffer &buffer)
{
    if (_fileh == nullptr || block >= blockCount())
        RETURN_ERROR_AS_TRUE();

    buffer.assign(blockSizeBytes, 0);
    if (block == 0)
        std::copy_n(bootBlock0, sizeof(bootBlock0), buffer.begin());
    else if (block == 1)
        std::copy_n(bootBlock1, sizeof(bootBlock1), buffer.begin());
    else
    {
        const uint32_t offset = (block - bootBlocks) * blockSizeBytes;
        if (offset < _size)
        {
            const size_t count = std::min<size_t>(blockSizeBytes, _size - offset);
            if (fnio::fseek(_fileh, offset, SEEK_SET) != 0 ||
                fnio::fread(buffer.data(), 1, count, _fileh) != count)
                RETURN_ERROR_AS_TRUE();
        }
    }
    RETURN_SUCCESS_AS_FALSE();
}
