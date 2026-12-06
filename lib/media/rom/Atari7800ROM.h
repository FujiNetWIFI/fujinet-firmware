#ifndef ATARI7800ROM_H
#define ATARI7800ROM_H

#include "ROMMedia.h"

#include <string>

class Atari7800ROM : public ROMMedia
{
protected:
    error_is_true attach() override;

public:
    static constexpr const char *extensions[] = {".a78"};

    Atari7800ROM(const std::string &path, fnFile *handle, fujiHost *host)
        : ROMMedia(path, handle, host) {}
};

#endif /* ATARI7800ROM_H */
