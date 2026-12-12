#ifdef BUILD_ADAM

#include "disk.h"
#include "debug.h"
#include "pinmap.h"

#ifdef PIN_TFT_BACKLIGHT
#include "adamFuji.h"
#include "adam_tdisplay.h"

static void display_slot(adamDisk *disk, const char *filename)
{
    const auto fuji = SYSTEM_BUS.theFuji;
    if (fuji == nullptr)
        return;

    for (unsigned slot = 0; slot < 4; ++slot)
    {
        if (fuji->get_disk_dev(slot) == disk)
        {
            adam_tdisplay::set_disk(slot, filename);
            return;
        }
    }
}
#endif

#define DDP_BLOCK_SIZE 1024
// The computer formats a disk by asking for this block.
static constexpr uint32_t FORMAT_BLOCK = 0xFACE;

adamDisk::adamDisk()
{
    device_active = false;
    blockNum = 0;
#ifndef ESP_PLATFORM
    _pc_no_response_deadline = true;
#endif
}

// Destructor
adamDisk::~adamDisk()
{
    _media.reset();
}

void adamDisk::reset()
{
    blockNum = INVALID_SECTOR_VALUE;
    _receive_acked = false;

    _status = STATUS_OK;
}

error_is_true adamDisk::mount(fnFile *fileh, const char *filename, uint32_t /*disksize*/,
                              disk_access_flags_t access_mode, fujiHost * /*host*/)
{
    Debug_printf("disk MOUNT %s\n", filename);

    unmount();

    if (fileh == nullptr || filename == nullptr)
    {
        device_active = false;
        RETURN_ERROR_AS_TRUE();
    }

    _media = Formats::open<BlockMedia>(filename, fileh, nullptr,
                                       !(access_mode & DISK_ACCESS_MODE_WRITE));
    if (_media == nullptr)
    {
        device_active = false;
        RETURN_ERROR_AS_TRUE();
    }

    device_active = true;
#ifdef PIN_TFT_BACKLIGHT
    display_slot(this, filename);
#endif
    RETURN_SUCCESS_AS_FALSE();
}

void adamDisk::unmount()
{
    Debug_print("disk UNMOUNT\n");

    if (_media != nullptr)
    {
        _media->close();
        _media.reset();
        _status = STATUS_OK;
        device_active = false;
    }
#ifdef PIN_TFT_BACKLIGHT
    display_slot(this, nullptr);
#endif
}

error_is_true adamDisk::write_blank(fnFile *fileh, const NewDiskRequest &req)
{
    uint8_t buf[256];

    // mount() takes the image size in 32 bits.
    if (req.numBlocks == 0 || req.numBlocks > UINT32_MAX / 1024)
        RETURN_ERROR_AS_TRUE();

    for (uint32_t b = 0; b < req.numBlocks; b++)
    {
        memset(buf, 0xE5, 256);

        fnio::fwrite(buf, 1, 256, fileh);
        fnio::fwrite(buf, 1, 256, fileh);
        fnio::fwrite(buf, 1, 256, fileh);
        fnio::fwrite(buf, 1, 256, fileh);
    }

    RETURN_SUCCESS_AS_FALSE();
}

void adamDisk::adamnet_control_send_block_num(const FujiAdamPacket &packet)
{
    u32le_t num;

    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);
    memcpy(&num, packet.data()->data(), sizeof(num));
    blockNum = num;

    if (_media == nullptr) {
        SYSTEM_BUS.transaction_error();
        return;
    }

    if (_media->blockCount() < 0x10000UL) // Smaller than 64MB?
    {
        blockNum &= 0xFFFF; // Mask off upper bits
    }

    Debug_printf("BLOCK: %lu\n", blockNum);

    if (blockNum == FORMAT_BLOCK && !isReadOnly())
    {
        _media->format();
    }

    ByteBuffer block;
    if (_media->readBlock(blockNum, block).is_error())
    {
        _status = STATUS_NO_BLOCK;
        SYSTEM_BUS.transaction_error();
        return;
    }
    _status = STATUS_OK;
    SYSTEM_BUS.transaction_send(block.data(), DDP_BLOCK_SIZE);
#ifdef PIN_TFT_BACKLIGHT
    adam_tdisplay::note_disk_activity();
#endif
}

void adamDisk::adamnet_control_send_block_data()
{
    if (_media == nullptr)
        return;

    SYSTEM_BUS.transaction_accept(TRANS_STATE::WILL_GET);
    ByteBuffer block(DDP_BLOCK_SIZE);
    if (SYSTEM_BUS.transaction_get(block.data(), DDP_BLOCK_SIZE).is_error())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

    if (is_config_device || isReadOnly())
    {
        Debug_printf("Refusing write to read-only disk, block %lu\n", blockNum);
        blockNum = 0xFFFFFFFF;
        SYSTEM_BUS.transaction_error();
        return;
    }

    Debug_printf("Block Data Write\n");

    error_is_true result = _media->writeBlock(blockNum, block);
    _status = result.is_error() ? STATUS_NO_BLOCK : STATUS_OK;

    blockNum = 0xFFFFFFFF;
    if (result.is_error())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }
    SYSTEM_BUS.transaction_success();
#ifdef PIN_TFT_BACKLIGHT
    adam_tdisplay::note_disk_activity();
#endif
}

void adamDisk::adamnet_control_send(const FujiAdamPacket &packet)
{
    if (packet.data()->size() == 5)
        adamnet_control_send_block_num(packet);
    else if (packet.data()->size() == DDP_BLOCK_SIZE)
        adamnet_control_send_block_data();
}

AdamNetStatus adamDisk::deviceStatus()
{
    AdamNetStatus status;

    status.length = DDP_BLOCK_SIZE;
    status.devtype = ADAMNET_DEVTYPE::BLOCK;

    status.status = 0x40;
    if (_media == nullptr)
        status.status |= STATUS_NO_MEDIA;
    else
        status.status |= _status;

    return status;
}

#endif /* BUILD_ADAM */
