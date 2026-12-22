#include "CoCoDMK.h"

// The start of the 16-byte header; the cart checks the rest.
struct DMKHeader
{
    uint8_t writeProtect;
    uint8_t tracks;
    u16le_t trackLength;
    uint8_t options;
} __attribute__((packed));

constexpr size_t DMK_HEADER_SIZE = 16;
constexpr uint8_t DMK_SINGLE_SIDED = 0x10;
constexpr uint8_t DMK_WRITE_PROTECTED = 0xFF;

uint32_t CoCoDMK::blockCount() const
{
    return (_size + COCO_DMK_BLOCK_SIZE - 1) / COCO_DMK_BLOCK_SIZE;
}

uint16_t CoCoDMK::blockSize(uint32_t block) const
{
    return block < blockCount() ? COCO_DMK_BLOCK_SIZE : 0;
}

error_is_true CoCoDMK::blockToOffset(uint32_t block, uint32_t &offset) const
{
    if (block >= blockCount())
        RETURN_ERROR_AS_TRUE();
    offset = block * COCO_DMK_BLOCK_SIZE;
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true CoCoDMK::readBlock(uint32_t block, ByteBuffer &buffer)
{
    uint32_t offset;
    if (_fileh == nullptr || blockToOffset(block, offset).is_error())
        RETURN_ERROR_AS_TRUE();

    size_t tail = _size - offset;
    if (tail >= COCO_DMK_BLOCK_SIZE)
        return BlockMedia::readBlock(block, buffer);

    buffer.assign(COCO_DMK_BLOCK_SIZE, 0);
    forgetPosition();
    RETURN_ERROR_IF(fnio::fseek(_fileh, offset, SEEK_SET) != 0
                    || fnio::fread(buffer.data(), 1, tail, _fileh) != tail);
}

error_is_true CoCoDMK::writeBlock(uint32_t block, const ByteBuffer &buffer)
{
    uint32_t offset;
    if (_fileh == nullptr || isReadOnly() || buffer.size() != COCO_DMK_BLOCK_SIZE
        || blockToOffset(block, offset).is_error())
        RETURN_ERROR_AS_TRUE();

    size_t tail = _size - offset;
    if (tail >= COCO_DMK_BLOCK_SIZE)
        return BlockMedia::writeBlock(block, buffer);

    forgetPosition();
    RETURN_ERROR_IF(fnio::fseek(_fileh, offset, SEEK_SET) != 0
                    || fnio::fwrite(buffer.data(), 1, tail, _fileh) != tail
                    || fnio::fflush(_fileh) != 0);
}

error_is_true CoCoDMK::attach()
{
    if (!matchExtension(_path, extensions).has_value())
        RETURN_ERROR_AS_TRUE();
    if (readSize().is_error() || _size < DMK_HEADER_SIZE)
        RETURN_ERROR_AS_TRUE();

    DMKHeader header;
    if (fnio::fread(&header, 1, sizeof(header), _fileh) != sizeof(header))
        RETURN_ERROR_AS_TRUE();
    forgetPosition();

    _writeProtected = header.writeProtect == DMK_WRITE_PROTECTED;
    _tracks = header.tracks;
    _sides = (header.options & DMK_SINGLE_SIDED) ? 1 : 2;
    RETURN_SUCCESS_AS_FALSE();
}
