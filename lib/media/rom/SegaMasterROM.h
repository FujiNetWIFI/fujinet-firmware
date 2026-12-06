#ifndef SEGAMASTERROM_H
#define SEGAMASTERROM_H

#include "ROMMedia.h"

#include <string>

class SegaMasterROM : public ROMMedia
{
protected:
    error_is_true attach() override;

public:
    static constexpr const char *extensions[] = {".sms"};

    SegaMasterROM(const std::string &path, fnFile *handle, fujiHost *host)
        : ROMMedia(path, handle, host) {}
};

#endif /* SEGAMASTERROM_H */
