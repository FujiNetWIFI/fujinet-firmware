#ifndef _MEDIA_TYPE_
#define _MEDIA_TYPE_

#include <stdio.h>
#include <stdint.h>
#include "global_types.h"

class MediaTypeDCD;

// What came of one write from the Mac: sectors stored, and sectors found but not stored
struct SectorWriteCount
{
    int stored = 0;
    int failed = 0;
};

#define INVALID_SECTOR_VALUE 65536

#define DISK_SECTORBUF_SIZE 512

#define DISK_BYTES_PER_SECTOR_SINGLE 128
#define DISK_BYTES_PER_SECTOR_DOUBLE 256
#define DISK_BYTES_PER_SECTOR_DOUBLE_DOUBLE 512

#define DISK_CTRL_STATUS_CLEAR 0x00

enum mediatype_t : uint8_t
{
    MEDIATYPE_UNKNOWN = 0,
    MEDIATYPE_MOOF,             // flux-level floppy disk image - https://applesaucefdc.com/moof-reference/
    MEDIATYPE_DCD,              // directly connected disk, uses one of the following
    MEDIATYPE_DSK,              // flat binary .dsk file
    MEDIATYPE_DC42,             // diskcopy 4.2 .image file - https://www.discferret.com/wiki/Apple_DiskCopy_4.2
    MEDIATYPE_SIT,              // StuffIt/BinHex archive (.sit/.sea/.hqx) carrying a disk image
    MEDIATYPE_COUNT
};

class MediaType
{
protected:
    FILE *_media_fileh = nullptr;
    uint32_t _media_image_size = 0;
    uint32_t _media_num_sectors = 0;
    uint16_t _media_sector_size = 512; //DISK_BYTES_PER_SECTOR_SINGLE;
    int32_t _media_last_sector = INVALID_SECTOR_VALUE;
    uint8_t _media_controller_status = DISK_CTRL_STATUS_CLEAR;
    bool _readonly = true;

public:
    // struct
    // {
    //     uint8_t num_tracks;
    //     uint8_t step_rate;
    //     uint8_t sectors_per_trackH;
    //     uint8_t sectors_per_trackL;
    //     uint8_t num_sides;
    //     uint8_t density;
    //     uint8_t sector_sizeH;
    //     uint8_t sector_sizeL;
    //     uint8_t drive_present;
    //     uint8_t reserved1;
    //     uint8_t reserved2;
    //     uint8_t reserved3;
    // } _percomBlock;

    uint32_t num_blocks;
    uint8_t num_sides;

    // FILE* fileptr() {return _media_fileh;}

    // uint8_t _media_sectorbuff[DISK_SECTORBUF_SIZE];

    mediatype_t _mediatype = MEDIATYPE_UNKNOWN;
    // bool _allow_hsio = true;
    bool floppy_emulation;

    virtual mediatype_t mount(FILE *f, uint32_t disksize) = 0;
    virtual void unmount();

    // Returns TRUE if an error condition occurred
    virtual bool format(uint16_t *responsesize);

    // Returns TRUE if an error condition occurred
    virtual bool read(uint32_t blockNum, uint8_t *buffer) = 0;
    // Returns TRUE if an error condition occurred
    virtual bool write(uint32_t blockNum, uint8_t *buffer) = 0;

    // virtual uint16_t sector_size(uint16_t sectornum);

    virtual bool status() = 0;

    // Floppy (MCI) track access, implemented by media that can be served
    // as a 3.5" GCR floppy (MOOF flux images, sector images run through
    // the GCR encoder). t is a track index: cylinder * 2 + side.
    // trackmap() for a track the image doesn't have, as in a MOOF's TMAP
    static constexpr uint8_t NO_TRACK = 0xFF;
    virtual uint8_t trackmap(uint8_t t) { return NO_TRACK; }
    virtual uint8_t *get_track(int t) { return nullptr; }
    virtual int track_len(int t) { return 0; }             // bytes
    virtual int num_bits(int t) { return 0; }
    uint8_t optimal_bit_timing = 16;                        // x 125 ns

    // Before mount(): a read-only mount never writes to the image
    void set_readonly(bool ro) { _readonly = ro; }
    bool isReadOnly() const { return _readonly; }
    // HD20 write-behind cache; nothing to do for other media
    virtual error_is_true flush() { RETURN_SUCCESS_AS_FALSE(); }
    virtual void flush_if_idle() {}
    // Floppy media that stores the sectors in the Mac's write stream
    virtual bool accepts_sector_writes() const { return false; }
    // bitCount bits the Mac wrote with the head at headCylinder and headSide
    virtual SectorWriteCount writeCapture(const uint8_t *bits, uint32_t bitCount,
                                          int headCylinder, int headSide)
    {
        return {};
    }
    // The HD20 volume behind this media, if any (for the web UI)
    virtual const MediaTypeDCD *dcd() const { return nullptr; }
    // Disk images in the file: more than one only for archives
    virtual int image_count() const { return 1; }

    // The media for a plain image of this type in a floppy or an HD20 slot,
    // or nullptr if it cannot go there
    static MediaType *create(mediatype_t type, bool floppy_slot);

    static mediatype_t discover_mediatype(const char *filename);

    // void dump_percom_block();
    // void derive_percom_block(uint16_t numSectors);

    virtual ~MediaType();
};

#endif // _MEDIA_TYPE_
