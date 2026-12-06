#ifndef ATARI5200ROM_H
#define ATARI5200ROM_H

#include "ROMMedia.h"

#include <string>

class Atari5200ROM : public ROMMedia
{
protected:
    error_is_true attach() override;

public:
    static constexpr const char *extensions[] = {".a52"};

    Atari5200ROM(const std::string &path, fnFile *handle, fujiHost *host)
        : ROMMedia(path, handle, host) {}
};

#endif /* ATARI5200ROM_H */
