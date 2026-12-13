#include "MacDriveMedia.h"

#include <algorithm>
#include <cstring>

#include "debug.h"

constexpr uint16_t PARTITION_MAP_SIGNATURE = 0x504D; // "PM"
constexpr uint32_t MAX_PARTITION_ENTRIES = 63;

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

success_is_true MacDriveMedia::findVolume(const ByteBuffer &block0)
{
    DriverDescriptor descriptor;
    std::memcpy(&descriptor, block0.data(), sizeof(descriptor));
    if (descriptor.signature != DRIVER_DESCRIPTOR_SIGNATURE)
        RETURN_ERROR_AS_FALSE();

    if (findHFSPartition().is_error())
    {
        Debug_printf("\r\nMac drive image has no Apple_HFS partition");
        RETURN_ERROR_AS_FALSE();
    }
    _info.kind = MacImageKind::DRIVE;
    RETURN_SUCCESS_AS_TRUE();
}

success_is_true MacDriveMedia::findHFSPartition()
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
