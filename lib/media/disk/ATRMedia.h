#ifndef ATRMEDIA_H
#define ATRMEDIA_H

#include "BlockMedia.h"

class fujiHost;
struct ATRLayout;

constexpr uint16_t ATR_HEADER_SIZE = 16;
constexpr uint16_t ATR_BOOT_SECTOR_SIZE = 128;
constexpr uint8_t ATR_BOOT_SECTORS = 3;

// An Atari ATR image: a 16-byte header, then the sectors in order. On a disk of
// 256-byte sectors the three boot sectors are still 128 bytes.
class ATRMedia : public BlockMedia
{
public:
    // A file of any name opens, since the header identifies an ATR.
    static constexpr const char *extensions[] = {".atr"};

    // host reopens the image read-write for a high-score sector; may be nullptr.
    ATRMedia(const std::string &path, fnFile *handle, fujiHost *host, bool readOnly)
        : BlockMedia(path, handle), _host(host), _readOnly(readOnly) {}

    uint8_t sideCount() const override;
    uint16_t cylinderCount() const override;
    TrackGeometry trackGeometry(uint16_t cylinder, uint8_t side) const override;
    uint32_t blockCount() const override { return _sectorCount; }
    uint16_t blockSize(uint32_t block) const override;

    // A high-score sector is writable even on a read-only mount.
    error_is_true writeBlock(uint32_t block, const ByteBuffer &buffer) override;

    bool isReadOnly() const override { return _readOnly && _highScoreCount == 0; }

    static success_is_true create(fnFile *file, uint16_t sectorSize, uint16_t numSectors);

protected:
    error_is_true attach() override;
    error_is_true blockToOffset(uint32_t block, uint32_t &offset) const override;

private:
    fujiHost *_host;
    bool _readOnly;
    uint16_t _sectorSize = 0;
    uint32_t _sectorCount = 0;
    const ATRLayout *_layout = nullptr;
    uint32_t _highScoreFirst = 0;
    uint8_t _highScoreCount = 0;

    bool isHighScoreBlock(uint32_t block) const;
};

#endif /* ATRMEDIA_H */
