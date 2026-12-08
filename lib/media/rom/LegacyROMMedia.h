#ifndef LEGACYROMMEDIA_H
#define LEGACYROMMEDIA_H

#include "ROMMedia.h"

#include <cstdint>
#include <memory_resource>
#include <optional>
#include <vector>

// A console cart that takes its board from a .cfg beside the image, passed through unread:
// the legacy way (docs/mapper-info.md). A new format returns a MapperLayout from
// mapperInfo() instead.
class LegacyROMMedia : public ROMMedia
{
protected:
    // What mapperInfo() sends ahead of the image: the .cfg, or what the format decides when
    // there's none.
    std::optional<std::pmr::vector<uint8_t>> _mapperInfo;

    // Reads the .cfg beside the image, if there is one, into _mapperInfo; an error only if
    // it's there but can't be read.
    error_is_true readMapperFile();

public:
    using ROMMedia::ROMMedia;

    MapperInfo mapperInfo() override;
};

#endif /* LEGACYROMMEDIA_H */
