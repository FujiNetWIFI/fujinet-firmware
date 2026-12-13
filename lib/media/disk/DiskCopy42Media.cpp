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
    RETURN_SUCCESS_AS_TRUE();
}
