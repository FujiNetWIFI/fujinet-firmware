#ifndef ATARI5200ROM_H
#define ATARI5200ROM_H

#include "LegacyROMMedia.h"

#include <cstdint>
#include <optional>
#include <string>

class Atari5200ROM : public LegacyROMMedia
{
protected:
    error_is_true attach() override;

public:
    static constexpr const char *extensions[] = {".a52", ".car"};

    Atari5200ROM(const std::string &path, fnFile *handle, fujiHost *host)
        : LegacyROMMedia(path, handle, host) {}

    size_result_t read(ByteBuffer &buffer, size_t length) override;

private:
    // The .car header's checksum, until the image has been read through and compared.
    std::optional<uint32_t> _checksum;
    uint32_t _sum = 0;
    size_t _position = 0;
};

#endif /* ATARI5200ROM_H */
