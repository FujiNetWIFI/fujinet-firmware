#include "ROMMedia.h"

// A .cfg is a few kilobytes at most, so a bigger file isn't one.
constexpr size_t MAPPER_FILE_MAX = 16_kB;

error_is_true ROMMedia::readSize()
{
    fnio::fseek(_fileh, 0, SEEK_END);
    long length = fnio::ftell(_fileh);
    fnio::fseek(_fileh, 0, SEEK_SET);
    if (length < 0)
        RETURN_ERROR_AS_TRUE();

    _size = length;
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true ROMMedia::readMapperFile()
{
    std::optional<std::string> mapperPath = findSibling(_host, _path, ".cfg");
    if (!mapperPath.has_value())
        RETURN_SUCCESS_AS_FALSE();

    _mapperInfo = contentsOfHostFile(_host, *mapperPath, MAPPER_FILE_MAX);
    RETURN_ERROR_IF(!_mapperInfo.has_value());
}

MapperInfo ROMMedia::mapperInfo()
{
    if (!_mapperInfo.has_value())
        return std::monostate();
    // Copy with the same allocator, so the copy stays in PSRAM too
    return std::pmr::vector<uint8_t>(*_mapperInfo, _mapperInfo->get_allocator());
}

size_result_t ROMMedia::read(ByteBuffer &buffer, size_t length)
{
    if (_fileh == nullptr)
        RETURN_SIZE_ERROR();

    buffer.resize(length);
    size_t rlen = fnio::fread(buffer.data(), 1, buffer.size(), _fileh);
    buffer.resize(rlen);
    RETURN_SIZE(buffer.size());
}

error_is_true ROMMedia::close()
{
    if (!_fileh)
        RETURN_ERROR_AS_TRUE();
    fnio::fclose(_fileh);
    _fileh = nullptr;
    RETURN_SUCCESS_AS_FALSE();
}
