#ifndef ATARI2600ROM_H
#define ATARI2600ROM_H

#include "ROMMedia.h"

#include <optional>
#include <memory_resource>
#include <vector>

class Atari2600ROM : public ROMMedia
{
protected:
    error_is_true attach() override;

public:
    static constexpr const char *extensions[] = {".bin", ".a26"};

    Atari2600ROM(const std::string &path, fnFile *handle, fujiHost *host)
        : ROMMedia(path, handle, host) {}

    MapperInfo mapperInfo() override;

private:
    std::optional<std::pmr::vector<uint8_t>> _mapperInfo;

    // A plain image says nothing of its board, so its code is read for one.
    error_is_true readMapper();
};

#endif /* ATARI2600ROM_H */
