#ifndef COLECOROM_H
#define COLECOROM_H

#include "LegacyROMMedia.h"

#include <string>

class ColecoROM : public LegacyROMMedia
{
protected:
    error_is_true attach() override;

public:
    static constexpr const char *extensions[] = {".col", ".rom", ".bin"};

    ColecoROM(const std::string &path, fnFile *handle, fujiHost *host)
        : LegacyROMMedia(path, handle, host) {}
};

#endif /* COLECOROM_H */
