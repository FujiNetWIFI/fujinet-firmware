#include "DiskCopy42Media.h"

#include <cstring>

constexpr uint16_t DC42_PRIVATE_WORD = 0x0100;

struct DC42Header
{
    uint8_t nameLength;
    char name[63];
    u32be_t dataSize;
    u32be_t tagSize;
    u32be_t dataChecksum;
    u32be_t tagChecksum;
    uint8_t diskEncoding;
    uint8_t formatByte;
    u16be_t privateWord;
} __attribute__((packed));
static_assert(sizeof(DC42Header) == 0x54, "DC42Header must be 84 bytes");

success_is_true DiskCopy42Media::findVolume(const ByteBuffer &block0)
{
    DC42Header header;
    std::memcpy(&header, block0.data(), sizeof(header));

    uint32_t dataSize = header.dataSize;
    if (header.privateWord != DC42_PRIVATE_WORD || dataSize == 0
        || dataSize % MAC_BLOCK_SIZE != 0 || dataSize > _size - sizeof(header))
        RETURN_ERROR_AS_FALSE();

    _dataOffset = sizeof(header);
    _blockCount = dataSize / MAC_BLOCK_SIZE;
    _info.kind = MacImageKind::DC42;

    uint32_t tagSize = header.tagSize;
    _tagOffset = 0;
    if (tagSize == _blockCount * MAC_TAG_SIZE && tagSize <= _size - sizeof(header) - dataSize)
        _tagOffset = sizeof(header) + dataSize;
    RETURN_SUCCESS_AS_TRUE();
}

error_is_true DiskCopy42Media::seekTags(uint32_t block)
{
    // Tags sit apart from the blocks, so the next block's read must seek
    forgetPosition();
    RETURN_ERROR_IF(block >= _blockCount
                    || fnio::fseek(_fileh, _tagOffset + block * MAC_TAG_SIZE, SEEK_SET) != 0);
}

error_is_true DiskCopy42Media::readTags(uint32_t block, ByteBuffer &tags)
{
    if (_tagOffset == 0)
        return HD20Media::readTags(block, tags);
    tags.resize(MAC_TAG_SIZE);
    RETURN_ERROR_IF(seekTags(block).is_error()
                    || fnio::fread(tags.data(), 1, MAC_TAG_SIZE, _fileh) != MAC_TAG_SIZE);
}

error_is_true DiskCopy42Media::writeTags(uint32_t block, const ByteBuffer &tags)
{
    if (_tagOffset == 0)
        return HD20Media::writeTags(block, tags);
    if (isReadOnly() || tags.size() != MAC_TAG_SIZE)
        RETURN_ERROR_AS_TRUE();
    RETURN_ERROR_IF(seekTags(block).is_error()
                    || fnio::fwrite(tags.data(), 1, MAC_TAG_SIZE, _fileh) != MAC_TAG_SIZE
                    || fnio::fflush(_fileh) != 0);
}
