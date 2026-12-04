#ifdef BUILD_LYNX

#include "disk.h"

#include <memory.h>
#include <string.h>

#include "lz4.h"
#include "../../include/debug.h"

#include "media.h"
#include "utils.h"


lynxDisk::lynxDisk()
{
    device_active = false;
    blockNum = 0;
}

// Destructor
lynxDisk::~lynxDisk()
{
    _media.reset();
}

void lynxDisk::reset()
{
    blockNum = INVALID_SECTOR_VALUE;

    if (_media != nullptr)
    {
        _media->_media_last_block = INVALID_SECTOR_VALUE - 1;
        _media->_media_controller_status = 0;
    }
}

error_is_true lynxDisk::mount(FILE *f, const char *filename, uint32_t disksize,
                              disk_access_flags_t access_mode, mediatype_t disk_type)
{
    mediatype_t mt = MEDIATYPE_UNKNOWN;

    Debug_printf("disk MOUNT %s\n", filename);

    // Destroy any existing MediaType
    _media.reset();

    // Determine MediaType based on filename extension
    if (disk_type == MEDIATYPE_UNKNOWN && filename != nullptr)
        disk_type = MediaType::discover_mediatype(filename);

    switch (disk_type)
    {
    case MEDIATYPE_ROM:
        _media = std::make_unique<MediaTypeROM>();
        mt = _media->mount(f, disksize);
        device_active = true;
        break;
    default:
        device_active = false;
        break;
    }

    RETURN_ERROR_IF(mt == MEDIATYPE_UNKNOWN);
}

void lynxDisk::unmount()
{
    Debug_print("disk UNMOUNT\n");

    if (_media != nullptr)
    {
        _media->unmount();
        _media.reset();
        device_active = false;
    }
}

error_is_true lynxDisk::write_blank(FILE *fileh, const NewDiskRequest &req)
{
    uint8_t buf[MEDIA_BLOCK_SIZE];

    // clear the temporary buffer
    memset(buf, 0x00, MEDIA_BLOCK_SIZE);

    for (uint32_t b = 0; b < req.numBlocks; b++)
    {
        if (fwrite(buf, 1, MEDIA_BLOCK_SIZE, fileh) != MEDIA_BLOCK_SIZE)
            RETURN_ERROR_AS_TRUE();
    }

    RETURN_SUCCESS_AS_FALSE();
}

void lynxDisk::read_block(uint32_t block)
{
    uint8_t compressed_block[MEDIA_BLOCK_SIZE*2];           // compressed data may be larger than blocksize
    uint8_t compression_type;

    if (_media == nullptr) {
        Debug_println("lynxdisk::read_block - _media is null");
        SYSTEM_BUS.transaction_error();
        return;
    }

    blockNum = block;       // save the block (caching?)

    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);

    // Read the block
    Debug_printf("lynxdisk::read_block - block: %lu\n", block);
    if (_media->read(block, nullptr).is_error()) {
        Debug_println("lynxdisk::read_block - media->read returned false");
        SYSTEM_BUS.transaction_error();
        return;
    }

    // Try compressing the block
    // using LZ4 for now, since Fujinet already supplied it
    // first byte sent is the compression type field, followed by data, up to 1024 bytes
    //
    // LZ4LIB_API int LZ4_compress_default(const char* src, char* dst, int srcSize, int dstCapacity);
    int c_size = LZ4_compress_default((const char *) _media->_media_blockbuff, (char *) &compressed_block[1], 1024, 1024);

    if ((c_size <= BLOCK_COMPRESS_CUTOFF) && (c_size > 0)) {
        Debug_printf("lynxdisk::read_block - sending compressed LZ4, size:%d\n", c_size);
        compressed_block[0] = BLOCK_LZ4;
        SYSTEM_BUS.transaction_send(compressed_block, c_size+1);
    }
    else {
        Debug_printf("lynxdisk::read_block - sending raw 1024 bytes, compressed size was: %d\n", c_size);
        compressed_block[0] = BLOCK_RAW;
        memcpy(&compressed_block[1], _media->_media_blockbuff, MEDIA_BLOCK_SIZE);
        SYSTEM_BUS.transaction_send(&compressed_block, MEDIA_BLOCK_SIZE+1);
    }
}

void lynxDisk::write_block(uint32_t block)
{
    if (_media == nullptr) {
        SYSTEM_BUS.transaction_error();
        return;
    }

    SYSTEM_BUS.transaction_accept(TRANS_STATE::WILL_GET);
    if (SYSTEM_BUS.transaction_get(_media->_media_blockbuff, MEDIA_BLOCK_SIZE).is_error())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

    error_is_true written = _media->write(block, false);

    blockNum = 0xFFFFFFFF;
    _media->_media_last_block = 0xFFFFFFFE;

    if (written.is_error())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }
    Debug_printf("lynxdisk::write_block - block:%ld written\n", block);
    SYSTEM_BUS.transaction_success();
}

void lynxDisk::comlynx_process(const FujiLynxPacket &packet)
{
    Debug_printf("lynxDisk::comlynx_process - command: %02X\n", (uint8_t) packet.command());

    switch (packet.command())
    {
    case CMD::DISK_READ:
        read_block(packet.param(0));
        break;
    case CMD::DISK_WRITE:
        write_block(packet.param(0));
        break;
    default:
        break;
    }
}


#endif /* BUILD_LYNX */
