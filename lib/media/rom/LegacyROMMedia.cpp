#include "LegacyROMMedia.h"

// A .cfg is a few kilobytes at most, so a bigger file isn't one.
constexpr size_t MAPPER_FILE_MAX = 16_kB;

error_is_true LegacyROMMedia::readMapperFile()
{
    std::optional<std::string> mapperPath = findSibling(_host, _path, ".cfg");
    if (!mapperPath.has_value())
        RETURN_SUCCESS_AS_FALSE();

    _mapperInfo = contentsOfHostFile(_host, *mapperPath, MAPPER_FILE_MAX);
    RETURN_ERROR_IF(!_mapperInfo.has_value());
}

MapperInfo LegacyROMMedia::mapperInfo()
{
    if (!_mapperInfo.has_value())
        return std::monostate();
    // Copy with the same allocator, so the copy stays in PSRAM too
    return std::pmr::vector<uint8_t>(*_mapperInfo, _mapperInfo->get_allocator());
}
