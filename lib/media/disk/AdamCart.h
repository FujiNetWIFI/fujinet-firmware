#ifndef ADAMCART_H
#define ADAMCART_H

#include "BlockMedia.h"

// Exposes a flat ColecoVision cartridge behind two ADAM boot blocks.
class AdamCart final : public BlockMedia
{
public:
    static constexpr const char *extensions[] = {".col", ".rom", ".bin"};

    AdamCart(const std::string &path, fnFile *handle, fujiHost *, bool)
        : BlockMedia(path, handle) {}

    uint8_t sideCount() const override { return 0; }
    uint16_t cylinderCount() const override { return 0; }
    uint32_t blockCount() const override;
    uint16_t blockSize(uint32_t block) const override;
    error_is_true readBlock(uint32_t block, ByteBuffer &buffer) override;
    bool isReadOnly() const override { return true; }

protected:
    error_is_true attach() override;
};

#endif /* ADAMCART_H */
