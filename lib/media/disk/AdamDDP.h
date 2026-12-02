#ifndef ADAMDDP_H
#define ADAMDDP_H

#include "BlockMedia.h"

class fujiHost;

constexpr uint16_t ADAM_DDP_BLOCK_SIZE = 1024;

// A Coleco ADAM Digital Data Pack: a tape, so 1K blocks in order with no tracks.
class AdamDDP : public BlockMedia
{
public:
    static constexpr const char *extensions[] = {".ddp"};

    AdamDDP(const std::string &path, fnFile *handle, fujiHost * /*host*/, bool readOnly)
        : BlockMedia(path, handle), _readOnly(readOnly) {}

    uint8_t sideCount() const override { return 0; }
    uint16_t cylinderCount() const override { return 0; }
    uint32_t blockCount() const override { return _size / ADAM_DDP_BLOCK_SIZE; }
    uint16_t blockSize(uint32_t block) const override;

    // Flushed straight away, since the computer may be reset at any moment.
    error_is_true writeBlock(uint32_t block, const ByteBuffer &buffer) override;

    bool isReadOnly() const override { return _readOnly; }

protected:
    error_is_true attach() override;
    error_is_true blockToOffset(uint32_t block, uint32_t &offset) const override;

private:
    bool _readOnly;
};

#endif /* ADAMDDP_H */
