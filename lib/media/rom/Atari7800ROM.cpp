#include "Atari7800ROM.h"

#include <cstring>

constexpr size_t A78_HEADER_SIZE = 128;
constexpr size_t A78_BANK_SIZE = 16_kB;

// An image with the 128-byte .a78 header must have ROM data after it. One
// without is taken only in whole 16K banks, the unit every cart and SuperGame
// bank comes in, since nothing else says it's a 7800 image.
error_is_true Atari7800ROM::attach()
{
    if (!matchExtension(_path, extensions).has_value())
        RETURN_ERROR_AS_TRUE();

    char signature[10];
    size_t got = fnio::fread(signature, 1, sizeof(signature), _fileh);
    bool hasHeader = got == sizeof(signature) && memcmp(signature + 1, "ATARI7800", 9) == 0;

    if (readSize().is_error() || _size == 0)
        RETURN_ERROR_AS_TRUE();

    if (hasHeader && _size <= A78_HEADER_SIZE)
        RETURN_ERROR_AS_TRUE();

    if (!hasHeader && _size % A78_BANK_SIZE != 0)
        RETURN_ERROR_AS_TRUE();

    // The cart takes a mapper= override from a .cfg beside the image, which is
    // passed through unread.
    if (readMapperFile().is_error())
        RETURN_ERROR_AS_TRUE();

    RETURN_SUCCESS_AS_FALSE();
}
