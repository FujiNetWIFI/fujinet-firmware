#include "Atari5200ROM.h"

#include <cstring>

#include "../../../include/debug.h"

constexpr size_t A52_SIZE_UNIT = 4_kB;

namespace
{

struct CARHeader
{
    char signature[4];
    u32be_t type;
    u32be_t checksum; // the sum of the ROM's bytes
    u32be_t unused;
} __attribute__((packed));
static_assert(sizeof(CARHeader) == 16, "CARHeader must be 16 bytes");

// The .car types that are 5200 carts; the rest are for the Atari computers.
enum class CARType : uint32_t
{
    STANDARD_32K = 4,
    TWO_CHIP_16K = 6,
    BOUNTY_BOB = 7,
    ONE_CHIP_16K = 16,
    STANDARD_8K = 19,
    STANDARD_4K = 20,
    SUPER_CART_64K = 71,
    SUPER_CART_128K = 72,
    SUPER_CART_256K = 73,
    SUPER_CART_512K = 74,
    BOUNTY_BOB_ALTERNATE = 159,
};

bool is5200Type(uint32_t type)
{
    switch (static_cast<CARType>(type))
    {
    case CARType::STANDARD_32K:
    case CARType::TWO_CHIP_16K:
    case CARType::BOUNTY_BOB:
    case CARType::ONE_CHIP_16K:
    case CARType::STANDARD_8K:
    case CARType::STANDARD_4K:
    case CARType::SUPER_CART_64K:
    case CARType::SUPER_CART_128K:
    case CARType::SUPER_CART_256K:
    case CARType::SUPER_CART_512K:
    case CARType::BOUNTY_BOB_ALTERNATE:
        return true;
    }
    return false;
}

} // namespace

// A .car is an Atari computer's cart as often as a 5200's, so its header must name a
// 5200 type. The same header is optional on an .a52. The cart reads the header too, and
// which types and sizes it can map is left to it.
error_is_true Atari5200ROM::attach()
{
    std::optional<std::string> extension = matchExtension(_path, extensions);
    if (!extension.has_value())
        RETURN_ERROR_AS_TRUE();

    CARHeader header;
    size_t got = fnio::fread(&header, 1, sizeof(header), _fileh);

    if (readSize().is_error() || _size == 0)
        RETURN_ERROR_AS_TRUE();

    bool hasHeader = got == sizeof(header) && memcmp(header.signature, "CART", 4) == 0
        && _size % A52_SIZE_UNIT == sizeof(header);
    if (hasHeader && _size <= sizeof(header))
        RETURN_ERROR_AS_TRUE();

    if (*extension == ".car")
    {
        if (!hasHeader || !is5200Type(header.type))
            RETURN_ERROR_AS_TRUE();
        _checksum = header.checksum;
    }

    // The cart takes a mapper= override from a .cfg beside the image, which is
    // passed through unread.
    if (readMapperFile().is_error())
        RETURN_ERROR_AS_TRUE();

    RETURN_SUCCESS_AS_FALSE();
}

// A wrong checksum is only logged: emulators run such an image, and so does the cart.
size_result_t Atari5200ROM::read(ByteBuffer &buffer, size_t length)
{
    size_result_t got = LegacyROMMedia::read(buffer, length);
    if (got.is_error() || !_checksum.has_value())
        return got;

    for (uint8_t value : buffer)
    {
        if (_position >= sizeof(CARHeader))
            _sum += value;
        _position++;
    }
    if (_position >= _size)
    {
        if (_sum != *_checksum)
            Debug_printv(".car checksum is %08lx, its ROM sums to %08lx\n",
                         static_cast<unsigned long>(*_checksum),
                         static_cast<unsigned long>(_sum));
        _checksum.reset();
    }
    return got;
}
