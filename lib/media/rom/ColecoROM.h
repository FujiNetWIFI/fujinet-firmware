#ifndef COLECOROM_H
#define COLECOROM_H

#include "ROMMedia.h"

#include <string>

class ColecoROM : public ROMMedia
{
protected:
    error_is_true attach() override;

public:
    static constexpr const char *extensions[] = {".col", ".rom", ".bin"};

    ColecoROM(const std::string &path, fnFile *handle, fujiHost *host)
        : ROMMedia(path, handle, host) {}
};

#endif /* COLECOROM_H */
