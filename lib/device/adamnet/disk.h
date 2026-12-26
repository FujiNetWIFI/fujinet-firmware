#ifndef ADAM_DISK_H
#define ADAM_DISK_H

#include <optional>

#include "FujiDiskDrive.h"
#include "mediatype.h"
#include "MediaFormats.h"
#include "disk/AdamCart.h"
#include "disk/AdamDDP.h"
#include "disk/AdamDSK.h"

#define STATUS_OK        0
#define STATUS_BAD_BLOCK 1
#define STATUS_NO_BLOCK  2
#define STATUS_NO_MEDIA  3
#define STATUS_NO_DRIVE  4

#define INVALID_SECTOR_VALUE 0xFFFFFFFF

class adamDisk : public FujiDiskDrive
{
public:
    using Formats = MediaFormats<MEDIATYPE_UNKNOWN,
                                 MediaFormat<AdamDDP, MEDIATYPE_DDP>,
                                 MediaFormat<AdamDSK, MEDIATYPE_DSK>,
                                 MediaFormat<AdamCart, MEDIATYPE_ROM>>;

private:
    uint8_t _status = STATUS_OK;

#ifdef ESP_PLATFORM
    TaskHandle_t diskTask;
#endif /* ESP_PLATFORM */

    unsigned long blockNum=INVALID_SECTOR_VALUE;

    // The computer asks again for a block it is still waiting on, so a repeat
    // must be answered from here rather than fetched from the image again.
    std::optional<uint32_t> _lastBlockNum;
    ByteBuffer _lastBlock;

    int64_t _seek_deadline = 0;
    int64_t _last_blocknum_us = 0;
    unsigned long _seek_block = INVALID_SECTOR_VALUE;
    bool _seek_is_read = false;
    // Set once we've ACKed this block's RECEIVE; further RECEIVEs for the same
    // block are stale re-polls to ignore. Cleared on a new block number / reset.
    bool _receive_acked = false;

    void adamnet_control_send_block_num(const FujiAdamPacket &packet);
    void adamnet_control_send_block_data();

protected:
    void adamnet_control_send(const FujiAdamPacket &packet) override;
    AdamNetStatus deviceStatus() override;

public:
    adamDisk();
    error_is_true mount(fnFile *fileh, const char *filename, uint32_t disksize,
                        disk_access_flags_t access_mode, fujiHost *host = nullptr) override;
    void unmount() override;
    struct NewDiskRequest {
        uint8_t hostSlot;
        uint8_t deviceSlot;
        u32le_t numBlocks;
        char filename[MAX_FILENAME_LEN];
    } __attribute__((packed));
    error_is_true write_blank(fnFile *f, const NewDiskRequest &req);
    void reset() override;

    ~adamDisk();
};

#endif /* ADAM_DISK_H */
