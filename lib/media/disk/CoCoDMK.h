#ifndef COCODMK_H
#define COCODMK_H

#include "BlockMedia.h"

class fujiHost;

constexpr uint16_t COCO_DMK_BLOCK_SIZE = 256;

// A DMK track image as raw 256-byte blocks, for a cart that decodes the tracks
// itself. The last block is the file's tail padded with zeros. Read-only: a
// block write would land in raw track data.
class CoCoDMK : public BlockMedia
{
public:
    static constexpr const char *extensions[] = {".dmk"};

    CoCoDMK(const std::string &path, fnFile *handle, fujiHost * /*host*/, bool /*readOnly*/)
        : BlockMedia(path, handle) {}

    uint8_t sideCount() const override { return _sides; }
    uint16_t cylinderCount() const override { return _tracks; }
    uint32_t blockCount() const override;
    uint16_t blockSize(uint32_t block) const override;
    error_is_true readBlock(uint32_t block, ByteBuffer &buffer) override;

    bool isReadOnly() const override { return true; }

protected:
    error_is_true attach() override;
    error_is_true blockToOffset(uint32_t block, uint32_t &offset) const override;

private:
    uint8_t _tracks = 0;
    uint8_t _sides = 0;
};

#endif /* COCODMK_H */
