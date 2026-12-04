#include "LynxImage.h"

#include <algorithm>

uint32_t LynxImage::blockCount() const
{
    return (_size + LYNX_IMAGE_BLOCK_SIZE - 1) / LYNX_IMAGE_BLOCK_SIZE;
}

uint16_t LynxImage::blockSize(uint32_t block) const
{
    return block < blockCount() ? LYNX_IMAGE_BLOCK_SIZE : 0;
}

error_is_true LynxImage::blockToOffset(uint32_t block, uint32_t &offset) const
{
    if (block >= blockCount())
        RETURN_ERROR_AS_TRUE();
    offset = block * LYNX_IMAGE_BLOCK_SIZE;
    RETURN_SUCCESS_AS_FALSE();
}

// The last block can be short in the file, so this reads what's stored and pads the rest.
error_is_true LynxImage::readBlock(uint32_t block, ByteBuffer &buffer)
{
    uint32_t offset;
    if (_fileh == nullptr || blockToOffset(block, offset).is_error())
        RETURN_ERROR_AS_TRUE();

    size_t stored = std::min<size_t>(LYNX_IMAGE_BLOCK_SIZE, _size - offset);
    buffer.assign(LYNX_IMAGE_BLOCK_SIZE, 0);

    // The base class's record of the handle's position doesn't see this read.
    forgetPosition();
    if (fnio::fseek(_fileh, offset, SEEK_SET) != 0)
        RETURN_ERROR_AS_TRUE();
    RETURN_ERROR_IF(fnio::fread(buffer.data(), 1, stored, _fileh) != stored);
}
