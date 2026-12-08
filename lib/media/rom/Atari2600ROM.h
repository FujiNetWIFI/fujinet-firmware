#ifndef ATARI2600ROM_H
#define ATARI2600ROM_H

#include "LegacyROMMedia.h"

class Atari2600ROM : public LegacyROMMedia
{
protected:
    error_is_true attach() override;

public:
    static constexpr const char *extensions[] = {".bin", ".a26"};

    Atari2600ROM(const std::string &path, fnFile *handle, fujiHost *host)
        : LegacyROMMedia(path, handle, host) {}

private:
    // A plain image says nothing of its board, so its code is read for one.
    error_is_true readMapper();
};

#endif /* ATARI2600ROM_H */
