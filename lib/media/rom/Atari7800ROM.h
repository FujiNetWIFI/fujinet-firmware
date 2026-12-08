#ifndef ATARI7800ROM_H
#define ATARI7800ROM_H

#include "LegacyROMMedia.h"

#include <string>

class Atari7800ROM : public LegacyROMMedia
{
protected:
    error_is_true attach() override;

public:
    static constexpr const char *extensions[] = {".a78"};

    Atari7800ROM(const std::string &path, fnFile *handle, fujiHost *host)
        : LegacyROMMedia(path, handle, host) {}
};

#endif /* ATARI7800ROM_H */
