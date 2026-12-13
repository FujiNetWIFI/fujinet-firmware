#ifndef _MEDIATYPE_FLOPPYIMAGE_
#define _MEDIATYPE_FLOPPYIMAGE_

#include <stdio.h>
#include <stdint.h>

#include <memory>

#include "mediaType.h"
#include "mediaTypeMOOF.h" // MAX_TRACKS
#include "disk/AppleGCRCodec.h"

/**
 * A 400K or 800K sector image served as a GCR floppy.
 *
 * Accepts raw sector images (.dsk/.img, 409600 or 819200 bytes) and
 * DiskCopy 4.2 images (.image, 84-byte header, data then tags). At mount
 * time every track is run through AppleGCRCodec into PSRAM, after which
 * it looks exactly like a MOOF to the floppy device:
 * trackmap()/get_track()/num_bits() hand the RMT streamer a bitstream.
 *
 * Writes: the Pico captures the Mac's write stream and the floppy device
 * hands it to writeCapture(), which decodes the sectors in it, updates the
 * image file, and patches the encoded track in place.
 */
class MediaTypeFloppyImage : public MediaType
{
private:
    uint8_t *trk_ptrs[MAX_TRACKS] = {};
    uint32_t trk_bits[MAX_TRACKS] = {};
    uint32_t trk_bytes[MAX_TRACKS] = {};

    uint32_t data_offset = 0;   // start of sector data in the file
    uint32_t data_size = 0;     // 409600 or 819200
    uint32_t tag_offset = 0;    // start of tag data, or 0 if none
    uint8_t format_byte = 0;    // 0x02 single sided, 0x22 double sided

    struct TrackFree
    {
        void operator()(void *buffer) const;
    };
    // Sectors found in a write, kept in PSRAM between writes
    std::unique_ptr<AppleGCRCodec::Disk35WrittenSector[], TrackFree> _written;

    bool parse_header(uint32_t disksize);
    bool encode_all_tracks();
    void free_tracks();
    // store one written sector (12 tag + 512 data) in the file and in the encoded track
    success_is_true write_sector(int cyl, int side, int sec, const uint8_t *in524);
    success_is_true storeWritten(const AppleGCRCodec::Disk35WrittenSector &sector,
                                 int headCylinder, int headSide);

public:
    MediaTypeFloppyImage() {};
    virtual ~MediaTypeFloppyImage() { free_tracks(); }

    virtual bool read(uint32_t blockNum, uint8_t *buffer) override { return true; };
    virtual bool write(uint32_t blockNum, uint8_t *buffer) override { return true; };
    virtual bool format(uint16_t *responsesize) override { return false; };

    virtual mediatype_t mount(FILE *f, uint32_t disksize) override;
    virtual void unmount() override;

    virtual bool status() override { return (_media_fileh != nullptr); }

    // the caller decides whether the mount is writable
    SectorWriteCount writeCapture(const uint8_t *bits, uint32_t bitCount, int headCylinder,
                                  int headSide) override;
    bool accepts_sector_writes() const override { return true; }
    uint8_t format() const { return format_byte; }

    uint8_t trackmap(uint8_t t) override
    {
        return (t < MAX_TRACKS && trk_ptrs[t]) ? t : NO_TRACK;
    }
    uint8_t *get_track(int t) override { return trk_ptrs[t]; }
    int track_len(int t) override { return trk_bytes[t]; }
    int num_bits(int t) override { return trk_bits[t]; }
};

#endif // _MEDIATYPE_FLOPPYIMAGE_
