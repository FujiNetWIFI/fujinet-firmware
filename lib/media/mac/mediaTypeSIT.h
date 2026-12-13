/*
 * mediaTypeSIT.h - a StuffIt/BinHex/MacBinary archive in a Mac slot. The disk
 * image inside is unpacked into PSRAM. In the floppy slot mount() hands it to
 * the media a plain floppy image would get and passes everything else through;
 * an HD20 takes the unpacked image from unpack() instead.
 */
#ifndef _MEDIATYPE_SIT_
#define _MEDIATYPE_SIT_

#include <cstdint>
#include <cstdio>
#include <memory>
#include "mediaType.h"

class MediaTypeSIT : public MediaType
{
public:
    // entry: which disk image of the archive, 1-based; 0 = the first
    explicit MediaTypeSIT(int entry) : _entry(entry) {}
    ~MediaTypeSIT() override;

    mediatype_t mount(FILE *f, uint32_t disksize) override;
    void unmount() override;
    // The unpacked image as a read/write stream, or nullptr. The caller closes
    // it before this object goes away, which frees the PSRAM under it.
    FILE *unpack(FILE *archive_fh);

    bool read(uint32_t blockNum, uint8_t *buffer) override { return _inner->read(blockNum, buffer); }
    bool write(uint32_t blockNum, uint8_t *buffer) override { return _inner->write(blockNum, buffer); }
    bool format(uint16_t *responsesize) override { return _inner->format(responsesize); }
    bool status() override { return _inner != nullptr && _inner->status(); }

    uint8_t trackmap(uint8_t t) override { return _inner->trackmap(t); }
    uint8_t *get_track(int t) override { return _inner->get_track(t); }
    int track_len(int t) override { return _inner->track_len(t); }
    int num_bits(int t) override { return _inner->num_bits(t); }

    bool accepts_sector_writes() const override { return _inner->accepts_sector_writes(); }
    SectorWriteCount writeCapture(const uint8_t *bits, uint32_t bitCount, int headCylinder,
                                  int headSide) override
    {
        return _inner->writeCapture(bits, bitCount, headCylinder, headSide);
    }
    int image_count() const override { return _image_count; }

private:
    int _entry;
    int _image_count = 0;
    std::unique_ptr<MediaType> _inner;  // the unpacked image's media

    FILE *_image_fh = nullptr;          // fmemopen over _image_buf, owned by _inner once mounted
                                        // or by the caller of unpack()
    uint8_t *_image_buf = nullptr;      // PSRAM
    uint32_t _image_len = 0;
    char _inner_filename[256] = {0};
    mediatype_t _image_type = MEDIATYPE_UNKNOWN; // MEDIATYPE_DC42 or MEDIATYPE_DSK
    uint8_t *_rsrc_buf = nullptr;       // resource fork, only kept to decode NDIF
    uint32_t _rsrc_len = 0;

    success_is_true extract(FILE *archive_fh);
    success_is_true classify();
    void release();
};

#endif // _MEDIATYPE_SIT_
