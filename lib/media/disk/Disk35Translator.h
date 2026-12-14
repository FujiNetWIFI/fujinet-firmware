#ifndef DISK35TRANSLATOR_H
#define DISK35TRANSLATOR_H

#include <memory>

#include "FluxMedia.h"
#include "AppleGCRCodec.h"
#include "HD20Media.h"

class fujiHost;

// A 400K or 800K Mac block image as the GCR tracks a 3.5" drive reads. Each
// block and its tags become a sector, and a sector the computer writes goes
// back into its block.
class Disk35Translator : public FluxMedia
{
public:
    Disk35Translator(const std::string &path, fnFile *handle, fujiHost *host, bool readOnly,
                     int archiveEntry)
        : FluxMedia(path, handle), _host(host), _readOnly(readOnly),
          _archiveEntry(archiveEntry)
    {
    }

    bool isReadOnly() const override
    {
        return _backingMedia == nullptr || _backingMedia->isReadOnly();
    }
    error_is_true close() override;
    // Stores every sector found in bits. startBit is unused: a 3.5" drive writes
    // whole sectors, each found by its own marks.
    error_is_true writeBits(uint8_t trackNumber, uint8_t side, uint32_t startBit,
                            const uint8_t *bits, uint32_t bitCount) override;

protected:
    fujiHost *_host;
    bool _readOnly;
    int _archiveEntry;

    // Encodes the tracks of backingMedia, an error if it isn't a 3.5" disk.
    error_is_true translate(std::unique_ptr<HD20Media> backingMedia);

private:
    std::unique_ptr<HD20Media> _backingMedia;
    uint8_t _format = 0;

    error_is_true encodeTracks();
    uint32_t firstBlock(uint8_t cylinder, uint8_t side) const;
    error_is_true encodeTrack(uint8_t cylinder, uint8_t side);
    success_is_true storeSector(const AppleGCRCodec::Disk35WrittenSector &sector,
                                uint8_t headCylinder, uint8_t headSide);
};

#endif /* DISK35TRANSLATOR_H */
