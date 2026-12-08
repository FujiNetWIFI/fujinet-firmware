#ifndef SEGAMASTERROM_H
#define SEGAMASTERROM_H

#include "LegacyROMMedia.h"

#include <string>

class SegaMasterROM : public LegacyROMMedia
{
protected:
    error_is_true attach() override;

public:
    static constexpr const char *extensions[] = {".sms"};

    SegaMasterROM(const std::string &path, fnFile *handle, fujiHost *host)
        : LegacyROMMedia(path, handle, host) {}
};

#endif /* SEGAMASTERROM_H */
