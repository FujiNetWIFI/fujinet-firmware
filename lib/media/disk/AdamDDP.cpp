#include "AdamDDP.h"

uint16_t AdamDDP::blockSize(uint32_t block) const
{
    return block < blockCount() ? ADAM_DDP_BLOCK_SIZE : 0;
}

error_is_true AdamDDP::blockToOffset(uint32_t block, uint32_t &offset) const
{
    if (block >= blockCount())
        RETURN_ERROR_AS_TRUE();
    offset = block * ADAM_DDP_BLOCK_SIZE;
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true AdamDDP::attach()
{
    if (!matchExtension(_path, extensions).has_value())
        RETURN_ERROR_AS_TRUE();
    RETURN_ERROR_IF(readSize().is_error() || blockCount() == 0);
}

error_is_true AdamDDP::writeBlock(uint32_t block, const ByteBuffer &buffer)
{
    if (BlockMedia::writeBlock(block, buffer).is_error())
        RETURN_ERROR_AS_TRUE();
    RETURN_ERROR_IF(fnio::fflush(_fileh) != 0);
}
