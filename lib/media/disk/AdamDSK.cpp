#include "AdamDSK.h"

uint16_t AdamDSK::blockSize(uint32_t block) const
{
    return block < blockCount() ? ADAM_DSK_BLOCK_SIZE : 0;
}

TrackGeometry AdamDSK::trackGeometry(uint16_t cylinder, uint8_t side) const
{
    if (cylinder >= cylinderCount() || side >= sideCount())
        return {0, 0};
    return {8, ADAM_DSK_SECTOR_SIZE};
}

uint32_t AdamDSK::halfOffset(uint32_t block, uint8_t half) const
{
    // The two sectors each block of a group of four uses, in that group's eight.
    static constexpr uint8_t GROUP_SECTORS[4][2] = {{0, 5}, {2, 7}, {4, 1}, {6, 3}};
    uint32_t sector = block / 4 * 8 + GROUP_SECTORS[block % 4][half];
    return sector * ADAM_DSK_SECTOR_SIZE;
}

error_is_true AdamDSK::attach()
{
    if (!matchExtension(_path, extensions).has_value())
        RETURN_ERROR_AS_TRUE();
    RETURN_ERROR_IF(readSize().is_error() || blockCount() == 0);
}

error_is_true AdamDSK::readBlock(uint32_t block, ByteBuffer &buffer)
{
    if (_fileh == nullptr || block >= blockCount())
        RETURN_ERROR_AS_TRUE();

    buffer.resize(ADAM_DSK_BLOCK_SIZE);
    for (uint8_t half = 0; half < 2; half++)
    {
        uint8_t *sector = buffer.data() + half * ADAM_DSK_SECTOR_SIZE;
        if (fnio::fseek(_fileh, halfOffset(block, half), SEEK_SET) != 0
            || fnio::fread(sector, 1, ADAM_DSK_SECTOR_SIZE, _fileh) != ADAM_DSK_SECTOR_SIZE)
            RETURN_ERROR_AS_TRUE();
    }
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true AdamDSK::writeBlock(uint32_t block, const ByteBuffer &buffer)
{
    if (_fileh == nullptr || _readOnly || block >= blockCount()
        || buffer.size() != ADAM_DSK_BLOCK_SIZE)
        RETURN_ERROR_AS_TRUE();

    for (uint8_t half = 0; half < 2; half++)
    {
        const uint8_t *sector = buffer.data() + half * ADAM_DSK_SECTOR_SIZE;
        if (fnio::fseek(_fileh, halfOffset(block, half), SEEK_SET) != 0
            || fnio::fwrite(sector, 1, ADAM_DSK_SECTOR_SIZE, _fileh) != ADAM_DSK_SECTOR_SIZE)
            RETURN_ERROR_AS_TRUE();
    }
    RETURN_ERROR_IF(fnio::fflush(_fileh) != 0);
}

error_is_true AdamDSK::format()
{
    ByteBuffer blank(ADAM_DSK_BLOCK_SIZE, 0xE5);
    for (uint32_t block = 0; block < blockCount(); block++)
    {
        if (writeBlock(block, blank).is_error())
            RETURN_ERROR_AS_TRUE();
    }
    RETURN_SUCCESS_AS_FALSE();
}
