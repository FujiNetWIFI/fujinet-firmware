/*
 * mediaTypeSIT.h - a StuffIt/BinHex/MacBinary archive in a Mac slot. The disk
 * image inside is unpacked into PSRAM for StuffItAdapter to serve.
 */
#ifndef _MEDIATYPE_SIT_
#define _MEDIATYPE_SIT_

#include <cstdint>
#include <cstdio>

#include "global_types.h"

class MediaTypeSIT
{
public:
    // entry: which disk image of the archive, 1-based; 0 = the first
    explicit MediaTypeSIT(int entry) : _entry(entry) {}
    ~MediaTypeSIT() { release(); }

    MediaTypeSIT(const MediaTypeSIT &) = delete;
    MediaTypeSIT &operator=(const MediaTypeSIT &) = delete;

    // The unpacked image as a read/write stream, or nullptr. The caller closes
    // it before this object goes away, which frees the PSRAM under it.
    FILE *unpack(FILE *archive_fh);
    // Disk images in the archive
    int image_count() const { return _image_count; }

private:
    int _entry;
    int _image_count = 0;

    FILE *_image_fh = nullptr;          // fmemopen over _image_buf, until unpack() hands it on
    uint8_t *_image_buf = nullptr;      // PSRAM
    uint32_t _image_len = 0;
    char _inner_filename[256] = {0};
    uint8_t *_rsrc_buf = nullptr;       // resource fork, only kept to decode NDIF
    uint32_t _rsrc_len = 0;

    success_is_true extract(FILE *archive_fh);
    success_is_true classify();
    void release();
};

#endif // _MEDIATYPE_SIT_
