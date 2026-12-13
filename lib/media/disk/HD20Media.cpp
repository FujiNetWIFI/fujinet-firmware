#include "HD20Media.h"

#include <algorithm>
#include <cstring>

#include "debug.h"

constexpr uint16_t DRIVER_DESCRIPTOR_SIGNATURE = 0x4552; // "ER"
constexpr uint16_t PARTITION_MAP_SIGNATURE = 0x504D;     // "PM"
constexpr uint16_t HFS_SIGNATURE = 0x4244;               // "BD"
constexpr uint16_t MFS_SIGNATURE = 0xD2D7;
constexpr uint16_t DC42_PRIVATE_WORD = 0x0100;
constexpr uint32_t MAX_PARTITION_ENTRIES = 63;
constexpr uint32_t VOLUME_HEADER_BLOCK = 2;
// The alternate volume header sits this many blocks from the end of the volume.
constexpr uint32_t ALTERNATE_HEADER_FROM_END = 2;
constexpr uint32_t MAX_CATALOG_SCAN_BLOCKS = 1024 * 1024 / MAC_BLOCK_SIZE;
constexpr uint32_t ROOT_FOLDER_ID = 2;
constexpr uint8_t CATALOG_FOLDER_RECORD = 1;
constexpr char SYSTEM_FOLDER_NAME[] = "System Folder";
constexpr size_t SYSTEM_FOLDER_NAME_LENGTH = sizeof(SYSTEM_FOLDER_NAME) - 1;

struct DC42Header
{
    uint8_t nameLength;
    char name[63];
    u32be_t dataSize;
    u32be_t tagSize;
    u32be_t dataChecksum;
    u32be_t tagChecksum;
    uint8_t diskEncoding;
    uint8_t formatByte;
    u16be_t privateWord;
} __attribute__((packed));
static_assert(sizeof(DC42Header) == 0x54, "DC42Header must be 84 bytes");

struct DriverDescriptor
{
    u16be_t signature;
    u16be_t blockSize;
} __attribute__((packed));

struct PartitionMapEntry
{
    u16be_t signature;
    u16be_t reserved;
    u32be_t mapBlockCount;
    u32be_t startBlock;
    u32be_t blockCount;
    char name[32];
    char type[32];
} __attribute__((packed));

struct HFSExtent
{
    u16be_t startBlock;
    u16be_t blockCount;
} __attribute__((packed));

// The MFS volume information block shares the fields up to the name.
struct HFSMasterDirectoryBlock
{
    u16be_t signature;
    u32be_t createDate;
    u32be_t modifyDate;
    u16be_t attributes;
    u16be_t rootFileCount;
    u16be_t bitmapStart;
    u16be_t allocationPointer;
    u16be_t allocationBlockCount;
    u32be_t allocationBlockSize;
    u32be_t clumpSize;
    u16be_t allocationStart;
    u32be_t nextCatalogID;
    u16be_t freeBlockCount;
    uint8_t nameLength;
    char name[27];
    u32be_t backupDate;
    u16be_t backupSequence;
    u32be_t writeCount;
    u32be_t extentsClumpSize;
    u32be_t catalogClumpSize;
    u16be_t rootFolderCount;
    u32be_t fileCount;
    u32be_t folderCount;
    u32be_t finderInfo[8];
    u16be_t volumeCacheSize;
    u16be_t bitmapCacheSize;
    u16be_t commonCacheSize;
    u32be_t extentsFileSize;
    HFSExtent extentsExtents[3];
    u32be_t catalogFileSize;
    HFSExtent catalogExtents[3];
} __attribute__((packed));
static_assert(sizeof(HFSMasterDirectoryBlock) == 162,
              "HFSMasterDirectoryBlock must be 162 bytes");

// The start of a catalog key naming a child of the root folder, and the folder
// record that follows the key.
struct CatalogKey
{
    u32be_t parentID;
    uint8_t nameLength;
} __attribute__((packed));

struct CatalogFolderRecord
{
    uint8_t recordType;
    uint8_t reserved;
    u16be_t flags;
    u16be_t valence;
    u32be_t folderID;
} __attribute__((packed));

error_is_true HD20Media::attach()
{
    if (!matchExtension(_path, extensions).has_value())
        RETURN_ERROR_AS_TRUE();
    return attachVolume();
}

error_is_true HD20Media::attachVolume()
{
    if (readSize().is_error() || _size < MAC_BLOCK_SIZE)
        RETURN_ERROR_AS_TRUE();

    _dataOffset = 0;
    _blockCount = _size / MAC_BLOCK_SIZE;

    ByteBuffer block0;
    if (readBlock(0, block0).is_error())
        RETURN_ERROR_AS_TRUE();

    DriverDescriptor descriptor;
    std::memcpy(&descriptor, block0.data(), sizeof(descriptor));

    if (findDC42(block0).is_success())
        _info.kind = MacImageKind::DC42;
    else if (descriptor.signature == DRIVER_DESCRIPTOR_SIGNATURE)
    {
        _info.kind = MacImageKind::DRIVE;
        if (findHFSPartition().is_error())
        {
            Debug_printf("\r\nMac drive image has no Apple_HFS partition");
            RETURN_ERROR_AS_TRUE();
        }
    }
    else
        _info.kind = MacImageKind::VOLUME;

    readVolumeHeader();
    if (_info.fileSystem == MacFileSystem::HFS)
        blessSystemFolder();
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true HD20Media::writeBlock(uint32_t block, const ByteBuffer &buffer)
{
    if (BlockMedia::writeBlock(block, buffer).is_error())
        RETURN_ERROR_AS_TRUE();
    // TNFS refuses a write larger than one packet, so stdio mustn't join blocks.
    RETURN_ERROR_IF(fnio::fflush(_fileh) != 0);
}

error_is_true HD20Media::blockToOffset(uint32_t block, uint32_t &offset) const
{
    if (block >= _blockCount)
        RETURN_ERROR_AS_TRUE();
    offset = _dataOffset + block * MAC_BLOCK_SIZE;
    RETURN_SUCCESS_AS_FALSE();
}

success_is_true HD20Media::findDC42(const ByteBuffer &block0)
{
    DC42Header header;
    std::memcpy(&header, block0.data(), sizeof(header));

    uint32_t dataSize = header.dataSize;
    if (header.privateWord != DC42_PRIVATE_WORD || dataSize == 0
        || dataSize % MAC_BLOCK_SIZE != 0 || dataSize > _size - sizeof(header))
        RETURN_ERROR_AS_FALSE();

    _dataOffset = sizeof(header);
    _blockCount = dataSize / MAC_BLOCK_SIZE;
    RETURN_SUCCESS_AS_TRUE();
}

success_is_true HD20Media::findHFSPartition()
{
    uint32_t entryCount = 1;
    ByteBuffer block;
    for (uint32_t entry = 1; entry <= entryCount && entry <= MAX_PARTITION_ENTRIES; entry++)
    {
        if (readBlock(entry, block).is_error())
            RETURN_ERROR_AS_FALSE();

        PartitionMapEntry partition;
        std::memcpy(&partition, block.data(), sizeof(partition));
        if (partition.signature != PARTITION_MAP_SIGNATURE)
            RETURN_ERROR_AS_FALSE();
        if (entry == 1)
            entryCount = partition.mapBlockCount;

        if (strncmp(partition.type, "Apple_HFS", sizeof(partition.type)) != 0)
            continue;

        uint32_t start = partition.startBlock;
        if (start >= _blockCount)
            RETURN_ERROR_AS_FALSE();
        _dataOffset = start * MAC_BLOCK_SIZE;
        _blockCount = std::min<uint32_t>(partition.blockCount, _blockCount - start);
        RETURN_SUCCESS_AS_TRUE();
    }
    RETURN_ERROR_AS_FALSE();
}

void HD20Media::readVolumeHeader()
{
    ByteBuffer block;
    if (readBlock(VOLUME_HEADER_BLOCK, block).is_error())
        return;

    HFSMasterDirectoryBlock mdb;
    std::memcpy(&mdb, block.data(), sizeof(mdb));
    if (mdb.signature == MFS_SIGNATURE)
        _info.fileSystem = MacFileSystem::MFS;
    else if (mdb.signature == HFS_SIGNATURE)
        _info.fileSystem = MacFileSystem::HFS;
    else
    {
        Debug_printf("\r\nMac volume has no MFS or HFS header; the Mac will call it damaged");
        return;
    }

    _info.name.assign(mdb.name, std::min<size_t>(mdb.nameLength, sizeof(mdb.name)));
    if (_info.fileSystem != MacFileSystem::HFS)
        return;

    // The allocation blocks, then the alternate header and a reserved block.
    uint32_t needed = mdb.allocationStart
        + mdb.allocationBlockCount * (mdb.allocationBlockSize / MAC_BLOCK_SIZE)
        + ALTERNATE_HEADER_FROM_END;
    _info.truncated = needed > _blockCount;
    if (_info.truncated)
        Debug_printf("\r\nMac volume needs %lu blocks but the image holds %lu",
                     static_cast<unsigned long>(needed),
                     static_cast<unsigned long>(_blockCount));
}

// A Mac only starts up from a volume whose header names its System Folder, and
// image tools often leave that zero. On a writable mount, name it.
void HD20Media::blessSystemFolder()
{
    ByteBuffer block;
    if (readBlock(VOLUME_HEADER_BLOCK, block).is_error())
        return;

    HFSMasterDirectoryBlock mdb;
    std::memcpy(&mdb, block.data(), sizeof(mdb));
    if (mdb.finderInfo[0] != 0)
    {
        _info.boot = MacBootState::BLESSED;
        return;
    }

    uint32_t blocksPerAllocation = mdb.allocationBlockSize / MAC_BLOCK_SIZE;
    uint32_t catalogBlock = mdb.allocationStart
        + mdb.catalogExtents[0].startBlock * blocksPerAllocation;
    uint32_t systemFolder = findSystemFolder(
        catalogBlock, std::min<uint32_t>(mdb.catalogExtents[0].blockCount,
                                         MAX_CATALOG_SCAN_BLOCKS));
    if (systemFolder == 0)
    {
        _info.boot = MacBootState::NO_SYSTEM;
        return;
    }

    _info.boot = MacBootState::UNBLESSED;
    if (isReadOnly())
        return;

    uint32_t alternate = _blockCount - ALTERNATE_HEADER_FROM_END;
    for (uint32_t header : {VOLUME_HEADER_BLOCK, alternate})
    {
        if (readBlock(header, block).is_error())
            return;
        std::memcpy(&mdb, block.data(), sizeof(mdb));
        mdb.finderInfo[0] = systemFolder;
        mdb.finderInfo[1] = ROOT_FOLDER_ID;
        std::memcpy(block.data(), &mdb, sizeof(mdb));
        if (writeBlock(header, block).is_error())
        {
            Debug_printf("\r\nMac volume header %lu not written",
                         static_cast<unsigned long>(header));
            return;
        }
    }
    _info.boot = MacBootState::BLESSED_NOW;
}

// The folder ID of "System Folder" in the root, from a catalog leaf record; 0
// if none is found.
uint32_t HD20Media::findSystemFolder(uint32_t catalogBlock, uint32_t catalogBlocks)
{
    // A key is its length byte, a reserved byte, then the CatalogKey and name.
    constexpr size_t KEY_START = 2;
    constexpr size_t NAME_AT = sizeof(CatalogKey);

    ByteBuffer block;
    for (uint32_t idx = 0; idx < catalogBlocks; idx++)
    {
        if (readBlock(catalogBlock + idx, block).is_error())
            return 0;

        for (size_t keyAt = KEY_START;
             keyAt + NAME_AT + SYSTEM_FOLDER_NAME_LENGTH <= block.size(); keyAt++)
        {
            CatalogKey key;
            std::memcpy(&key, &block[keyAt], sizeof(key));
            if (key.parentID != ROOT_FOLDER_ID || key.nameLength != SYSTEM_FOLDER_NAME_LENGTH
                || std::memcmp(&block[keyAt + NAME_AT], SYSTEM_FOLDER_NAME,
                               SYSTEM_FOLDER_NAME_LENGTH) != 0)
                continue;

            // The record follows the key at the next even offset.
            size_t keyLength = block[keyAt - KEY_START];
            size_t record = (keyAt - KEY_START + 1 + keyLength + 1) & ~size_t(1);
            if (record + sizeof(CatalogFolderRecord) > block.size())
                continue;

            CatalogFolderRecord folder;
            std::memcpy(&folder, &block[record], sizeof(folder));
            if (folder.recordType == CATALOG_FOLDER_RECORD)
                return folder.folderID;
        }
    }
    return 0;
}
