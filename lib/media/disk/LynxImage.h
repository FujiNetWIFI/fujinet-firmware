#ifndef LYNXIMAGE_H
#define LYNXIMAGE_H

#include "BlockMedia.h"

constexpr uint16_t LYNX_IMAGE_BLOCK_SIZE = 1024;

// Any file, which the Lynx reads from a disk drive a 1K block at a time, so even
// a cartridge ROM is disk media here rather than ROMMedia: nothing on this bus
// takes a push. The last block is padded with zeros.
class LynxImage : public BlockMedia
{
public:
    LynxImage(const std::string &path, fnFile *handle) : BlockMedia(path, handle) {}

    uint8_t sideCount() const override { return 0; }
    uint16_t cylinderCount() const override { return 0; }
    uint32_t blockCount() const override;
    uint16_t blockSize(uint32_t block) const override;

    error_is_true readBlock(uint32_t block, ByteBuffer &buffer) override;

    bool isReadOnly() const override { return true; }

protected:
    error_is_true attach() override { return readSize(); }
    error_is_true blockToOffset(uint32_t block, uint32_t &offset) const override;
};

#endif /* LYNXIMAGE_H */
