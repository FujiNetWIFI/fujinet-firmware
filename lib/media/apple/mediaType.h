#ifndef _MEDIA_TYPE_
#define _MEDIA_TYPE_

#include <stdint.h>
#include "fnio.h"
#include"../fuji/fujiHost.h"

#define INVALID_SECTOR_VALUE 65536

#define DISK_SECTORBUF_SIZE 512

#define DISK_BYTES_PER_SECTOR_SINGLE 128
#define DISK_BYTES_PER_SECTOR_DOUBLE 256
#define DISK_BYTES_PER_SECTOR_DOUBLE_DOUBLE 512

#define DISK_CTRL_STATUS_CLEAR 0x00

enum mediatype_t : uint8_t
{
    MEDIATYPE_UNKNOWN = 0,
    MEDIATYPE_DO,
    MEDIATYPE_DSK,
    MEDIATYPE_PO,
    MEDIATYPE_WOZ,
    MEDIATYPE_2MG,
    MEDIATYPE_COUNT
};

class MediaType
{
protected:
    fnFile *_media_fileh = nullptr;
    fnFile *oldFileh = nullptr; /* Temp fileh for high score enabled games */
    fnFile *hsFileh = nullptr; /* Temp fileh for high score enabled games */

    uint32_t _media_image_size = 0;
    uint32_t _media_num_sectors = 0;
    uint16_t _media_sector_size = DISK_BYTES_PER_SECTOR_SINGLE;
    int32_t _media_last_sector = INVALID_SECTOR_VALUE;
    uint8_t _media_controller_status = DISK_CTRL_STATUS_CLEAR;
    uint16_t _high_score_block_lb = 0; /* High score block (lower bound) to allow write. 1-65535 */
    uint16_t _high_score_block_ub = 0; /* High score block (upper bound) to allow write. 1-65535 */

public:
    uint32_t num_blocks;

    char _disk_filename[256];
    fujiHost *_media_host = nullptr;
    fnFile *_media_hsfileh = nullptr;
    bool high_score_enabled = false;

    mediatype_t _mediatype = MEDIATYPE_UNKNOWN;
    bool diskiiemulation;

    virtual mediatype_t mount(fnFile *f, uint32_t disksize) = 0;
    virtual void unmount();

    virtual error_is_true format(uint16_t *responsesize);

    virtual error_is_true read(uint32_t blockNum, uint16_t *count, uint8_t* buffer) = 0;
    virtual error_is_true write(uint32_t blockNum, uint16_t *count, uint8_t* buffer) = 0;
    // The disk bytes the computer wrote on a Disk II track, starting trackBegin
    // bits into it
    virtual error_is_true writeNibbles(int quarterTrack, size_t trackBegin,
                                       const uint8_t *nibbles, size_t count) = 0;

    virtual success_is_true status() = 0;

    static mediatype_t discover_mediatype(const char *filename);
    static mediatype_t discover_dsk_mediatype(fnFile* f, uint32_t disksize);
    static mediatype_t discover_mediatype(fnFile *f, const char *filename, uint32_t disksize,
                                          mediatype_t disk_type);

    virtual ~MediaType();
};

#endif // _MEDIA_TYPE_
