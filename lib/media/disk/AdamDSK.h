#ifndef ADAMDSK_H
#define ADAMDSK_H

#include "BlockMedia.h"

class fujiHost;

constexpr uint16_t ADAM_DSK_BLOCK_SIZE = 1024;
constexpr uint16_t ADAM_DSK_SECTOR_SIZE = 512;

// A Coleco ADAM disk: each 1K block is two 512-byte sectors, stored with a 5:1
// interleave, so every four blocks share eight sectors and a block's halves
// aren't side by side. A 160K image is the standard disk of 40 tracks; any
// other size reports none.
class AdamDSK : public BlockMedia
{
public:
    static constexpr const char *extensions[] = {".dsk"};

    AdamDSK(const std::string &path, fnFile *handle, fujiHost * /*host*/, bool readOnly)
        : BlockMedia(path, handle), _readOnly(readOnly) {}

    uint8_t sideCount() const override { return isStandardDisk() ? 1 : 0; }
    uint16_t cylinderCount() const override { return isStandardDisk() ? 40 : 0; }
    TrackGeometry trackGeometry(uint16_t cylinder, uint8_t side) const override;
    uint32_t blockCount() const override { return _size / ADAM_DSK_BLOCK_SIZE; }
    uint16_t blockSize(uint32_t block) const override;

    error_is_true readBlock(uint32_t block, ByteBuffer &buffer) override;
    // Flushed straight away, since the computer may be reset at any moment.
    error_is_true writeBlock(uint32_t block, const ByteBuffer &buffer) override;
    error_is_true format() override;

    bool isReadOnly() const override { return _readOnly; }

protected:
    error_is_true attach() override;

private:
    bool _readOnly;

    bool isStandardDisk() const { return _size == 40 * 8 * ADAM_DSK_SECTOR_SIZE; }

    // Where the sector holding half (0 or 1) of block starts.
    uint32_t halfOffset(uint32_t block, uint8_t half) const;
};

#endif /* ADAMDSK_H */
