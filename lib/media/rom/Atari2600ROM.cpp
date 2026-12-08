#include "Atari2600ROM.h"

#include <cstring>
#include <string>

#include "Atari2600Mapper.h"
#include "../../../include/PSRAMMemoryResource.h"

// A .cfg is a few kilobytes at most, so a bigger file isn't one.
constexpr size_t MAPPER_FILE_MAX = 16_kB;

// MegaBoy's 64K is the biggest board the cart could serve, so nothing bigger is read for one.
constexpr size_t A2600_READ_MAX = 64_kB;

// The sizes the cart picks a bankswitching scheme from; anything else it refuses.
constexpr size_t A2600_FIXED_SIZES[] = {
    2_kB, 4_kB, 8_kB,
    8_kB + 3,       // PP
    12_kB, 16_kB,
    29_kB,          // DPC+
    32_kB, 64_kB, 128_kB, 256_kB,
};

// DPC (Pitfall II): 8K of program and 2K of graphics, plus a few bytes
constexpr size_t A2600_DPC_MIN = 10_kB;
constexpr size_t A2600_DPC_MAX = 10_kB + 256;

// The Supercharger: whole tape loads, 8K of pages and a 256-byte header each
constexpr size_t A2600_AR_LOAD = 8_kB + 256;
constexpr size_t A2600_AR_MAX = 64_kB;

// 3E+ banks in 1K units
constexpr size_t A2600_3EPLUS_UNIT = 1024;
constexpr size_t A2600_3EPLUS_MAX = 64_kB;

// ELF and ACE images carry a header and can be any size
constexpr char A2600_ELF_MAGIC[] = "\x7F" "ELF";
constexpr const char *A2600_ACE_MAGICS[] = {"ACE-UF00", "ACE-PC00", "ACE-UC00"};

namespace
{

bool isPlainSize(size_t size)
{
    for (size_t fixedSize : A2600_FIXED_SIZES)
        if (size == fixedSize)
            return true;
    if (size >= A2600_DPC_MIN && size <= A2600_DPC_MAX)
        return true;
    if (size % A2600_AR_LOAD == 0 && size <= A2600_AR_MAX)
        return true;
    return size % A2600_3EPLUS_UNIT == 0 && size <= A2600_3EPLUS_MAX;
}

bool hasHeader(const char *magic, size_t got)
{
    if (got >= 4 && memcmp(magic, A2600_ELF_MAGIC, 4) == 0)
        return true;
    for (const char *aceMagic : A2600_ACE_MAGICS)
        if (got == 8 && memcmp(magic, aceMagic, 8) == 0)
            return true;
    return false;
}

} // namespace

// There's no header on a plain 2600 image, so its size is all there is to check:
// one of the sizes the cart maps, or an ELF or ACE image, which say what they are.
error_is_true Atari2600ROM::attach()
{
    if (!matchExtension(_path, extensions).has_value())
        RETURN_ERROR_AS_TRUE();

    char magic[8] = {};
    size_t got = fnio::fread(magic, 1, sizeof(magic), _fileh);

    if (readSize().is_error() || _size == 0)
        RETURN_ERROR_AS_TRUE();

    bool plain = isPlainSize(_size);
    if (!plain && !hasHeader(magic, got))
        RETURN_ERROR_AS_TRUE();

    // The cart takes the board from a mapper= line: a .cfg beside the image overrides
    // what the image's code says.
    std::optional<std::string> mapperPath = findSibling(_host, _path, ".cfg");
    if (mapperPath.has_value())
    {
        _mapperInfo = contentsOfHostFile(_host, *mapperPath, MAPPER_FILE_MAX);
        if (!_mapperInfo.has_value())
            RETURN_ERROR_AS_TRUE();
    }
    else if (plain && _size <= A2600_READ_MAX)
        return readMapper();

    RETURN_SUCCESS_AS_FALSE();
}

error_is_true Atari2600ROM::readMapper()
{
    // Stateless: it only decides where the bytes go, PSRAM first on the ESP32
    static PSRAMMemoryResource psram;
    std::pmr::vector<uint8_t> image(_size, &psram);
    size_t got = fnio::fread(image.data(), 1, image.size(), _fileh);
    if (got != image.size() || fnio::fseek(_fileh, 0, SEEK_SET) != 0)
        RETURN_ERROR_AS_TRUE();

    auto board = atari2600Mapper(image);
    if (board.has_value())
    {
        std::string line = "mapper=" + std::string(*board) + "\n";
        _mapperInfo.emplace(line.begin(), line.end(), &psram);
    }
    RETURN_SUCCESS_AS_FALSE();
}

MapperInfo Atari2600ROM::mapperInfo()
{
    if (!_mapperInfo.has_value())
        return std::monostate();
    // Copy with the same allocator, so the copy stays in PSRAM too
    return std::pmr::vector<uint8_t>(*_mapperInfo, _mapperInfo->get_allocator());
}
