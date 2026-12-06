#ifndef ROMMEDIA_H
#define ROMMEDIA_H

#include "media.h"

#include <cstdint>
#include <memory_resource>
#include <optional>
#include <string>
#include <vector>
#include <variant>

class fujiHost;

// An address range the cart maps a bank into, switched by writes to a register
// range; regBase == regTop means no register.
struct MapperWindow
{
    uint32_t regBase, regTop, windowBase, windowTop;
};

// An address range that shows what another range shows.
struct MapperMirror
{
    uint32_t mirrorBase, mirrorTop, source;
};

// The windows and mirrors the cart sets up for bank switching.
struct MapperLayout
{
    std::vector<MapperWindow> windows;
    std::vector<MapperMirror> mirrors;
};

using MapperInfo = std::variant<
    std::monostate,
    std::pmr::vector<uint8_t>,
    MapperLayout
>;

class ROMMedia : public Media
{
protected:
    fujiHost *_host;
    size_t _size = 0;

    // What mapperInfo() sends ahead of the image: a .cfg beside it, or what the format
    // decides when there's none.
    std::optional<std::pmr::vector<uint8_t>> _mapperInfo;

    // Sets _size from the file; an error if the length can't be read.
    error_is_true readSize();

    // Reads the .cfg beside the image, if there is one, into _mapperInfo, passed through
    // unread for the cart; an error only if it's there but can't be read.
    error_is_true readMapperFile();

public:
    // host lets a format look for a sibling file, such as a mapper, until paths
    // become URLs; may be nullptr.
    ROMMedia(const std::string &path, fnFile *handle, fujiHost *host)
        : Media(path, handle), _host(host) {}

    bool isReadOnly() const override { return true; }

    // Length in bytes of what read() returns: the whole file, header included.
    virtual size_t size() const { return _size; }

    // Returns the next chunk of the image; a short or empty buffer means
    // the end. An error is reserved for I/O failure.
    virtual size_result_t read(ByteBuffer &buffer, size_t length);

    virtual MapperInfo mapperInfo();

    error_is_true close() override;
};

#endif /* ROMMEDIA_H */
