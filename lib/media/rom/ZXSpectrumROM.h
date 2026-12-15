#ifndef ZXSPECTRUMROM_H
#define ZXSPECTRUMROM_H

#include "ROMMedia.h"

// A 16K Interface 2 cartridge, which the card serves in place of the Spectrum's ROM.
class ZXSpectrumROM : public ROMMedia
{
protected:
    error_is_true attach() override;

public:
    static constexpr const char *extensions[] = {".rom"};

    ZXSpectrumROM(const std::string &path, fnFile *handle, fujiHost *host)
        : ROMMedia(path, handle, host) {}
};

#endif /* ZXSPECTRUMROM_H */
