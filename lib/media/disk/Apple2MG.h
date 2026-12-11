#ifndef APPLE2MG_H
#define APPLE2MG_H

// Apple II disk images, read and written as 512-byte ProDOS blocks.
//
// Images with a 2MG header: .2mg
//   A 64-byte header comes first, then the blocks in ProDOS order. The header is
//   spotted by its "2IMG" signature, so this applies whatever the file is named.
//   The header's own sector order field is not read.
//
// Images that are only sector data: .po, .hdv, .do, and .dsk
//   Without a 2MG header, a file with any other name is refused.
//   The size comes first:
//   Under 140K is a DOS 3.2 disk, which isn't supported.
//   Over 160K (40 tracks) is ProDOS order.
//   From 140K to 160K the order is worked out from a ProDOS or DOS 3.3 file
//   system on the disk. Only if neither is found does the name decide: DOS 3.3
//   order for .do and .dsk, ProDOS order for .po and .hdv.

#include <optional>

#include "BlockMedia.h"

class fujiHost;

constexpr uint16_t APPLE2_BLOCK_SIZE = 512;
constexpr uint16_t APPLE2_SECTOR_SIZE = 256;

// The order an image stores a 5.25" disk's sectors in.
enum class Apple2SectorOrder : uint8_t
{
    DOS,
    PRODOS,
};

// An image the size of a 5.25" or 3.5" disk has that disk's tracks; any other
// size is a volume with none.
class Apple2MG : public BlockMedia
{
public:
    static constexpr const char *extensions[] = {".dsk", ".do", ".po", ".hdv", ".2mg"};

    // host reopens the image read-write for a high-score block; may be nullptr.
    Apple2MG(const std::string &path, fnFile *handle, fujiHost *host, bool readOnly)
        : BlockMedia(path, handle), _host(host), _readOnly(readOnly) {}

    uint8_t sideCount() const override { return _sides; }
    uint16_t cylinderCount() const override { return _cylinders; }
    TrackGeometry trackGeometry(uint16_t cylinder, uint8_t side) const override;
    uint32_t blockCount() const override { return _dataSize / APPLE2_BLOCK_SIZE; }
    uint16_t blockSize(uint32_t block) const override;

    error_is_true readBlock(uint32_t block, ByteBuffer &buffer) override;
    // A high-score block is writable even when the image is read-only.
    error_is_true writeBlock(uint32_t block, const ByteBuffer &buffer) override;

    // A high-score disk takes writes to its high-score blocks even when mounted
    // read-only, and the computer skips writing to a disk that reports read-only.
    bool isReadOnly() const override { return _readOnly && !hasHighScoreBlocks(); }
    Apple2SectorOrder sectorOrder() const { return _order; }
    bool hasHighScoreBlocks() const { return _highScoreFirst > 0; }

    // Writes a 2MG header for numBlocks ProDOS-order blocks that start right after it.
    static success_is_true write2MGHeader(fnFile *fileh, uint32_t numBlocks);

protected:
    error_is_true attach() override;
    error_is_true blockToOffset(uint32_t block, uint32_t &offset) const override;

private:
    fujiHost *_host;
    bool _readOnly;
    uint32_t _dataOffset = 0;
    uint32_t _dataSize = 0;
    Apple2SectorOrder _order = Apple2SectorOrder::PRODOS;
    uint16_t _highScoreFirst = 0;
    uint16_t _highScoreLast = 0;
    uint16_t _cylinders = 0;
    uint8_t _sides = 0;
    uint16_t _sectorSize = 0; // 256 on a 5.25" disk, 512 on a 3.5" one

    void setGeometry();

    // The order of an image of size bytes with no header, as described above;
    // nullopt for a size that isn't supported. Moves handle.
    static std::optional<Apple2SectorOrder> detectOrder(const std::string &path,
                                                        fnFile *handle, uint32_t size);
    error_is_true attach2MG();
    bool isHighScoreBlock(uint32_t block) const;
    // A block is one 512-byte piece in ProDOS order, and two 256-byte DOS
    // sectors that aren't side by side in DOS order.
    uint8_t piecesPerBlock() const { return _order == Apple2SectorOrder::DOS ? 2 : 1; }
    uint32_t pieceOffset(uint32_t block, uint8_t piece) const;
    error_is_true writePieces(fnFile *file, uint32_t block, const ByteBuffer &buffer) const;
};

#endif /* APPLE2MG_H */
