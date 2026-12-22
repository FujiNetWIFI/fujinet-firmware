#ifndef COCODSK_H
#define COCODSK_H

#include "BlockMedia.h"

class fujiHost;
struct JVCHeader;

constexpr uint16_t COCO_DSK_SECTOR_SIZE = 256;
constexpr uint8_t COCO_DSK_SECTORS_TRACK = 18;
// Track 17, sector 18: unused by Disk BASIC
constexpr uint32_t COCO_DSK_HIGH_SCORE_BLOCK = 323;
constexpr uint8_t COCO_DSK_HIGH_SCORE_RANGES = 4;

// A CoCo or Dragon disk: 256-byte sectors stored in LSN order, after the JVC header
// a .dsk has when its size isn't a multiple of 256, described as one side of 18-sector
// tracks. A two-sided JVC image with a blank side 1 that isn't OS-9 is served as side 0.
class CoCoDSK : public BlockMedia
{
public:
    static constexpr const char *extensions[] = {".dsk", ".vhd"};

    // host reopens the image read-write for a high-score sector; may be nullptr.
    CoCoDSK(const std::string &path, fnFile *handle, fujiHost *host, bool readOnly)
        : BlockMedia(path, handle), _host(host), _readOnly(readOnly) {}

    uint8_t sideCount() const override { return 1; }
    uint16_t cylinderCount() const override;
    uint32_t blockCount() const override
    {
        return (_size - _headerSize) / COCO_DSK_SECTOR_SIZE / _trackStride;
    }
    uint16_t blockSize(uint32_t block) const override;

    // A high-score sector is writable even on a read-only mount.
    error_is_true writeBlock(uint32_t block, const ByteBuffer &buffer) override;

    bool isReadOnly() const override { return _readOnly && _highScoreRangeCount == 0; }

protected:
    error_is_true attach() override;
    error_is_true blockToOffset(uint32_t block, uint32_t &offset) const override;

private:
    struct HighScoreRange
    {
        uint16_t start;
        uint16_t count;
    };

    fujiHost *_host;
    bool _readOnly;
    uint8_t _headerSize = 0;
    uint8_t _trackStride = 1;  // 2: only side 0 of a two-sided image is served
    uint8_t _highScoreRangeCount = 0;
    HighScoreRange _highScoreRanges[COCO_DSK_HIGH_SCORE_RANGES];

    error_is_true readHeader(JVCHeader &header);
    error_is_true readImageSector(uint32_t sector, uint8_t *data);
    bool isOS9Disk();
    bool sideOneIsBlank();
    void readHighScoreMarker();
    bool isHighScoreBlock(uint32_t block) const;
};

#endif /* COCODSK_H */
