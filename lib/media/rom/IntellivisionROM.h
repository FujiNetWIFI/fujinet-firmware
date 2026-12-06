#ifndef INTELLIVISIONROM_H
#define INTELLIVISIONROM_H

#include "ROMMedia.h"

#include <string>

class IntellivisionROM : public ROMMedia
{
protected:
    error_is_true attach() override;

public:
    static constexpr const char *extensions[] = {".int", ".itv", ".bin", ".rom"};

    IntellivisionROM(const std::string &path, fnFile *handle, fujiHost *host)
        : ROMMedia(path, handle, host) {}
};

#endif /* INTELLIVISIONROM_H */
