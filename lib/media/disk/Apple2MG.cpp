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

#include "Apple2MG.h"

#include "fujiHost.h"

#include <cstring>

// The two DOS 3.3 logical sectors that hold each ProDOS block of a track.
static constexpr uint8_t PRODOS_TO_DOS[8][2] = {
    {0, 14}, {13, 12}, {11, 10}, {9, 8}, {7, 6}, {5, 4}, {3, 2}, {1, 15},
};

constexpr uint32_t APPLE2_TRACK_SIZE = 16 * APPLE2_SECTOR_SIZE;
constexpr uint32_t APPLE2_140K = 35 * APPLE2_TRACK_SIZE;
constexpr uint32_t APPLE2_160K = 40 * APPLE2_TRACK_SIZE;
constexpr uint8_t DOS_CATALOG_TRACK = 17;
constexpr uint32_t APPLE2_400K = 400 * 1024;
constexpr uint32_t APPLE2_800K = 800 * 1024;
// A 3.5" disk's 80 cylinders are five zones of 16, with 12 sectors a track in
// the outer zone and one fewer in each zone further in.
constexpr uint8_t APPLE2_ZONE_CYLINDERS = 16;
constexpr uint8_t APPLE2_OUTER_ZONE_SECTORS = 12;
constexpr uint32_t APPLE2_VOLUME_HEADER_BLOCK = 2;

struct TwoMGHeader
{
    char id[4];
    char creator[4];
    u16le_t headerSize;
    u16le_t version;
    u32le_t format;
    u32le_t flags;
    u32le_t blocks;
    u32le_t dataOffset;
    u32le_t dataLength;
    u32le_t commentOffset;
    u32le_t commentLength;
    u32le_t creatorOffset;
    u32le_t creatorLength;
    // FujiNet keeps a high-score block range here, after "HI".
    char highScoreMarker[2];
    u16le_t highScoreFirst;
    u16le_t highScoreLast;
    uint8_t reserved[10];
} __attribute__((packed));
static_assert(sizeof(TwoMGHeader) == 64, "a 2MG header is 64 bytes");

constexpr uint32_t TWOMG_FORMAT_PRODOS = 1;

// The start of a ProDOS volume directory header, in block 2.
struct ProDOSVolumeHeader
{
    u16le_t previousBlock;
    u16le_t nextBlock;
    uint8_t storageTypeAndNameLength;
    uint8_t unused[0x24];
    u16le_t totalBlocks;
} __attribute__((packed));

void Apple2MG::setGeometry()
{
    for (uint16_t tracks : {35, 36, 40})
    {
        if (_dataSize == tracks * APPLE2_TRACK_SIZE)
        {
            _cylinders = tracks;
            _sides = 1;
            _sectorSize = APPLE2_SECTOR_SIZE;
            return;
        }
    }
    if (_dataSize == APPLE2_400K || _dataSize == APPLE2_800K)
    {
        _cylinders = 5 * APPLE2_ZONE_CYLINDERS;
        _sides = _dataSize == APPLE2_800K ? 2 : 1;
        _sectorSize = APPLE2_BLOCK_SIZE;
    }
}

TrackGeometry Apple2MG::trackGeometry(uint16_t cylinder, uint8_t side) const
{
    if (cylinder >= _cylinders || side >= _sides)
        return {0, 0};
    if (_sectorSize == APPLE2_SECTOR_SIZE)
        return {16, APPLE2_SECTOR_SIZE};
    return {static_cast<uint8_t>(APPLE2_OUTER_ZONE_SECTORS - cylinder / APPLE2_ZONE_CYLINDERS),
            APPLE2_BLOCK_SIZE};
}

uint16_t Apple2MG::blockSize(uint32_t block) const
{
    return block < blockCount() ? APPLE2_BLOCK_SIZE : 0;
}

uint32_t Apple2MG::pieceOffset(uint32_t block, uint8_t piece) const
{
    if (_order == Apple2SectorOrder::PRODOS)
        return _dataOffset + block * APPLE2_BLOCK_SIZE;
    uint32_t track = block / 8;
    return _dataOffset + track * APPLE2_TRACK_SIZE
           + PRODOS_TO_DOS[block % 8][piece] * APPLE2_SECTOR_SIZE;
}

error_is_true Apple2MG::blockToOffset(uint32_t block, uint32_t &offset) const
{
    if (block >= blockCount() || _order != Apple2SectorOrder::PRODOS)
        RETURN_ERROR_AS_TRUE();
    offset = pieceOffset(block, 0);
    RETURN_SUCCESS_AS_FALSE();
}

static bool hasProDOSVolumeHeaderAt(fnFile *handle, uint32_t offset, uint32_t size)
{
    ProDOSVolumeHeader header;
    if (fnio::fseek(handle, offset, SEEK_SET) != 0
        || fnio::fread(&header, 1, sizeof(header), handle) != sizeof(header))
        return false;
    return header.previousBlock == 0 && header.storageTypeAndNameLength >> 4 == 0xF
           && header.totalBlocks == size / APPLE2_BLOCK_SIZE;
}

// A DOS 3.3 catalog runs down track 17, each sector naming the one below it, so
// where those links are found shows the order of the file.
static bool hasDOSCatalogIn(fnFile *handle, Apple2SectorOrder order)
{
    for (uint8_t sector : {14, 13})
    {
        uint8_t slot = order == Apple2SectorOrder::DOS ? sector : 15 - sector;
        uint8_t link[3]; // unused, then the next track and sector
        if (fnio::fseek(handle, DOS_CATALOG_TRACK * APPLE2_TRACK_SIZE
                                    + slot * APPLE2_SECTOR_SIZE, SEEK_SET) != 0
            || fnio::fread(link, 1, sizeof(link), handle) != sizeof(link)
            || link[1] != DOS_CATALOG_TRACK || link[2] != sector - 1)
            return false;
    }
    return true;
}

std::optional<Apple2SectorOrder> Apple2MG::detectOrder(const std::string &path,
                                                       fnFile *handle, uint32_t size)
{
    if (size < APPLE2_140K)
        return std::nullopt;
    if (size > APPLE2_160K)
        return Apple2SectorOrder::PRODOS;

    // A ProDOS volume header is in block 2, wherever the order puts that.
    if (hasProDOSVolumeHeaderAt(handle, APPLE2_VOLUME_HEADER_BLOCK * APPLE2_BLOCK_SIZE, size))
        return Apple2SectorOrder::PRODOS;
    if (hasProDOSVolumeHeaderAt(
            handle, PRODOS_TO_DOS[APPLE2_VOLUME_HEADER_BLOCK][0] * APPLE2_SECTOR_SIZE, size))
        return Apple2SectorOrder::DOS;

    for (Apple2SectorOrder order : {Apple2SectorOrder::DOS, Apple2SectorOrder::PRODOS})
        if (hasDOSCatalogIn(handle, order))
            return order;

    return matchExtension(path, {".do", ".dsk"}).has_value() ? Apple2SectorOrder::DOS
                                                             : Apple2SectorOrder::PRODOS;
}

error_is_true Apple2MG::attach2MG()
{
    TwoMGHeader header;
    if (fnio::fread(&header, 1, sizeof(header), _fileh) != sizeof(header))
        RETURN_ERROR_AS_TRUE();

    _dataOffset = sizeof(header);
    _dataSize = _size - _dataOffset;

    if (memcmp(header.highScoreMarker, "HI", 2) == 0 && header.highScoreFirst > 0)
    {
        _highScoreFirst = header.highScoreFirst;
        _highScoreLast = header.highScoreLast == 0 ? _highScoreFirst : header.highScoreLast;
    }
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true Apple2MG::attach()
{
    if (readSize().is_error())
        RETURN_ERROR_AS_TRUE();

    char signature[4];
    bool is2MG = fnio::fread(signature, 1, sizeof(signature), _fileh) == sizeof(signature)
                 && memcmp(signature, "2IMG", sizeof(signature)) == 0;
    if (fnio::fseek(_fileh, 0, SEEK_SET) != 0)
        RETURN_ERROR_AS_TRUE();

    if (is2MG)
    {
        if (attach2MG().is_error())
            RETURN_ERROR_AS_TRUE();
    }
    else
    {
        if (!matchExtension(_path, {".dsk", ".do", ".po", ".hdv"}).has_value())
            RETURN_ERROR_AS_TRUE();
        _dataSize = _size;
        std::optional<Apple2SectorOrder> order = detectOrder(_path, _fileh, _dataSize);
        if (!order.has_value())
            RETURN_ERROR_AS_TRUE();
        _order = *order;
    }
    forgetPosition();

    setGeometry();
    // DOS order only describes whole 5.25" disks.
    if (_order == Apple2SectorOrder::DOS && _sectorSize != APPLE2_SECTOR_SIZE)
        RETURN_ERROR_AS_TRUE();
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true Apple2MG::readBlock(uint32_t block, ByteBuffer &buffer)
{
    if (_order == Apple2SectorOrder::PRODOS)
        return BlockMedia::readBlock(block, buffer);

    if (_fileh == nullptr || block >= blockCount())
        RETURN_ERROR_AS_TRUE();
    buffer.resize(APPLE2_BLOCK_SIZE);
    for (uint8_t piece = 0; piece < 2; piece++)
    {
        if (fnio::fseek(_fileh, pieceOffset(block, piece), SEEK_SET) != 0
            || fnio::fread(buffer.data() + piece * APPLE2_SECTOR_SIZE, 1, APPLE2_SECTOR_SIZE,
                           _fileh) != APPLE2_SECTOR_SIZE)
            RETURN_ERROR_AS_TRUE();
    }
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true Apple2MG::writePieces(fnFile *file, uint32_t block,
                                      const ByteBuffer &buffer) const
{
    uint16_t length = APPLE2_BLOCK_SIZE / piecesPerBlock();
    for (uint8_t piece = 0; piece < piecesPerBlock(); piece++)
    {
        if (fnio::fseek(file, pieceOffset(block, piece), SEEK_SET) != 0
            || fnio::fwrite(buffer.data() + piece * length, 1, length, file) != length)
            RETURN_ERROR_AS_TRUE();
    }
    RETURN_ERROR_IF(fnio::fflush(file) != 0);
}

bool Apple2MG::isHighScoreBlock(uint32_t block) const
{
    return _highScoreFirst > 0 && block >= _highScoreFirst && block <= _highScoreLast;
}

error_is_true Apple2MG::writeBlock(uint32_t block, const ByteBuffer &buffer)
{
    if (_fileh == nullptr || block >= blockCount() || buffer.size() != APPLE2_BLOCK_SIZE)
        RETURN_ERROR_AS_TRUE();

    if (!isHighScoreBlock(block))
    {
        if (_readOnly)
            RETURN_ERROR_AS_TRUE();
        if (_order == Apple2SectorOrder::PRODOS)
            return BlockMedia::writeBlock(block, buffer);
        forgetPosition();
        return writePieces(_fileh, block, buffer);
    }

    if (_host == nullptr)
        RETURN_ERROR_AS_TRUE();

    fnFile *writable = _host->fnfile_open(_path.c_str(), nullptr, 0, "rb+");
    if (writable == nullptr)
        RETURN_ERROR_AS_TRUE();
    error_is_true result = writePieces(writable, block, buffer);
    fnio::fclose(writable);

    // The write went through another handle, so this one's cache and position are stale.
    fnio::finvalidate_cache(_fileh);
    forgetPosition();
    return result;
}

success_is_true Apple2MG::write2MGHeader(fnFile *fileh, uint32_t numBlocks)
{
    TwoMGHeader header = {};
    memcpy(header.id, "2IMG", sizeof(header.id));
    memcpy(header.creator, "FUJI", sizeof(header.creator));
    header.headerSize = sizeof(header);
    header.version = 1;
    header.format = TWOMG_FORMAT_PRODOS;
    header.blocks = numBlocks;
    header.dataOffset = sizeof(header);
    header.dataLength = numBlocks * APPLE2_BLOCK_SIZE;
    RETURN_SUCCESS_IF(fnio::fwrite(&header, sizeof(header), 1, fileh) == 1);
}
