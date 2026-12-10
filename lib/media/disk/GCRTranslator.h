#ifndef GCRTRANSLATOR_H
#define GCRTRANSLATOR_H

#include <memory>

#include "BlockMedia.h"
#include "FluxMedia.h"

class fujiHost;

// A 5.25" Apple II block image as the tracks a Disk II reads. Each track's
// eight 512-byte ProDOS blocks become 16 sectors, 6-and-2 encoded, and a sector
// the computer writes goes back into its block.
class GCRTranslator : public FluxMedia
{
public:
    GCRTranslator(const std::string &path, fnFile *handle, fujiHost *host, bool readOnly)
        : FluxMedia(path, handle), _host(host), _readOnly(readOnly) {}

    bool isReadOnly() const override
    {
        return _backingMedia == nullptr || _backingMedia->isReadOnly();
    }
    error_is_true close() override;
    error_is_true writeBits(uint8_t trackNumber, uint8_t side, uint32_t startBit,
                            const uint8_t *bits, uint32_t bitCount) override;

protected:
    fujiHost *_host;
    bool _readOnly;

    // Encodes the tracks of backingMedia, an error if a Disk II can't read it.
    error_is_true translate(std::unique_ptr<BlockMedia> backingMedia);

private:
    std::unique_ptr<BlockMedia> _backingMedia;

    success_is_true fitsDisk2() const;
    error_is_true encodeTracks();
    error_is_true encodeTrack(uint8_t cylinder);
};

#endif /* GCRTRANSLATOR_H */
