#ifndef LYNX_DISK_H
#define LYNX_DISK_H

#include "FujiDiskDrive.h"
#include "mediatype.h"
#include "disk/LynxImage.h"

typedef enum
{
    BLOCK_RAW = 0,
    BLOCK_LZSA2,
    BLOCK_LZ4
} block_compression_t;

#define BLOCK_COMPRESS_CUTOFF   950
#define INVALID_SECTOR_VALUE    0xFFFFFFFF


class lynxDisk : public FujiDiskDrive
{
private:

    unsigned long blockNum=INVALID_SECTOR_VALUE;

    void comlynx_process(const FujiLynxPacket &packet) override;
    void read_block(uint32_t block);
    void write_block(uint32_t block);

public:
    lynxDisk();
    error_is_true mount(fnFile *fileh, const char *filename, uint32_t disksize,
                        disk_access_flags_t access_mode, fujiHost *host = nullptr) override;
    void unmount() override;
    struct NewDiskRequest {
        uint8_t hostSlot;
        uint8_t deviceSlot;
        u32le_t numBlocks;
        char filename[MAX_FILENAME_LEN];
    } __attribute__((packed));
    error_is_true write_blank(FILE *f, const NewDiskRequest &req);
    virtual void reset() override;

    ~lynxDisk();
};

#endif /* LYNX_DISK_H */
