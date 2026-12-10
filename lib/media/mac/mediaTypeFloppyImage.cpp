#ifdef BUILD_MAC

#include "mediaTypeFloppyImage.h"
#include "disk/AppleGCRCodec.h"

#include <string.h>
#include <stdlib.h>
#include "../../include/debug.h"

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#define TRACK_ALLOC(n) heap_caps_malloc((n), MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM)
#define TRACK_FREE(p)  heap_caps_free(p)
#else
#define TRACK_ALLOC(n) malloc(n)
#define TRACK_FREE(p)  free(p)
#endif

static inline uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

// Work out where the sector data lives: raw image or DiskCopy 4.2.
bool MediaTypeFloppyImage::parse_header(uint32_t disksize)
{
    uint8_t hdr[0x54];

    data_offset = 0;
    tag_offset = 0;

    if (disksize == AppleGCRCodec::DISK35_400K_BYTES
        || disksize == AppleGCRCodec::DISK35_800K_BYTES)
    {
        data_size = disksize;
    }
    else
    {
        // DiskCopy 4.2: 64-byte pascal name, then data size, tag size,
        // checksums, disk format, format byte, magic 0x0100
        if (fseek(_media_fileh, 0, SEEK_SET) || fread(hdr, 1, sizeof(hdr), _media_fileh) != sizeof(hdr))
        {
            Debug_printf("\nFloppy image: cannot read header");
            return false;
        }
        uint32_t dsize = be32(&hdr[0x40]);
        uint32_t tsize = be32(&hdr[0x44]);
        uint16_t magic = (hdr[0x52] << 8) | hdr[0x53];
        if (magic != 0x0100
            || (dsize != AppleGCRCodec::DISK35_400K_BYTES
                && dsize != AppleGCRCodec::DISK35_800K_BYTES))
        {
            Debug_printf("\nFloppy image: %lu bytes is not a 400K/800K raw image or a DiskCopy 4.2 image",
                         (unsigned long)disksize);
            return false;
        }
        if (0x54 + dsize + tsize > disksize)
        {
            Debug_printf("\nFloppy image: DiskCopy 4.2 header claims more data than the file holds");
            return false;
        }
        data_offset = 0x54;
        data_size = dsize;
        if (tsize
            == (dsize / AppleGCRCodec::DISK35_SECTOR_SIZE) * AppleGCRCodec::DISK35_TAG_SIZE)
            tag_offset = 0x54 + dsize;
        Debug_printf("\nFloppy image: DiskCopy 4.2, %luK data, %s tags, disk format %u, format byte %02x",
                     (unsigned long)dsize / 1024, tag_offset ? "with" : "no", hdr[0x50], hdr[0x51]);
    }

    if (data_size == AppleGCRCodec::DISK35_800K_BYTES)
    {
        num_sides = 2;
        format_byte = AppleGCRCodec::DISK35_FORMAT_DOUBLE_SIDED;
    }
    else
    {
        num_sides = 1;
        format_byte = AppleGCRCodec::DISK35_FORMAT_SINGLE_SIDED;
    }
    num_blocks = data_size / AppleGCRCodec::DISK35_SECTOR_SIZE;
    return true;
}

void MediaTypeFloppyImage::free_tracks()
{
    for (int i = 0; i < MAX_TRACKS; i++)
    {
        if (trk_ptrs[i])
            TRACK_FREE(trk_ptrs[i]);
        trk_ptrs[i] = nullptr;
        trk_bits[i] = 0;
        trk_bytes[i] = 0;
    }
}

bool MediaTypeFloppyImage::encode_all_tracks()
{
    uint8_t sectors[AppleGCRCodec::DISK35_MAX_SECTORS * AppleGCRCodec::DISK35_SECTOR_SIZE];
    uint8_t tags[AppleGCRCodec::DISK35_MAX_SECTORS * AppleGCRCodec::DISK35_TAG_SIZE];
    size_t total = 0;

    for (int cyl = 0; cyl < AppleGCRCodec::DISK35_CYLINDERS; cyl++)
    {
        int nsec = AppleGCRCodec::disk35SectorsPerTrack(cyl);
        size_t tbytes = AppleGCRCodec::disk35TrackBytes(cyl);

        for (int side = 0; side < num_sides; side++)
        {
            int t = cyl * 2 + side;
            // image layout: per cylinder, side 0 sectors then side 1 sectors
            uint32_t first_sector =
                static_cast<uint32_t>(AppleGCRCodec::disk35SectorsBefore(cyl)) * num_sides
                + static_cast<uint32_t>(side * nsec);

            if (fseek(_media_fileh,
                      data_offset + first_sector * AppleGCRCodec::DISK35_SECTOR_SIZE, SEEK_SET)
                || fread(sectors, 1, nsec * AppleGCRCodec::DISK35_SECTOR_SIZE, _media_fileh)
                       != static_cast<size_t>(nsec) * AppleGCRCodec::DISK35_SECTOR_SIZE)
            {
                Debug_printf("\nFloppy image: read error at cylinder %d side %d", cyl, side);
                return false;
            }
            const uint8_t *tagp = nullptr;
            if (tag_offset)
            {
                if (fseek(_media_fileh,
                          tag_offset + first_sector * AppleGCRCodec::DISK35_TAG_SIZE, SEEK_SET)
                        == 0
                    && fread(tags, 1, nsec * AppleGCRCodec::DISK35_TAG_SIZE, _media_fileh)
                           == static_cast<size_t>(nsec) * AppleGCRCodec::DISK35_TAG_SIZE)
                    tagp = tags;
            }

            trk_ptrs[t] = (uint8_t *)TRACK_ALLOC(tbytes);
            if (trk_ptrs[t] == nullptr)
            {
                Debug_printf("\nFloppy image: out of memory at track %d (%u bytes so far)", t,
                             static_cast<unsigned>(total));
                return false;
            }
            uint32_t nbits = AppleGCRCodec::encodeDisk35Track(
                sectors, tagp, cyl, side, format_byte, trk_ptrs[t], tbytes);
            if (nbits == 0)
            {
                Debug_printf("\nFloppy image: encoding failed at cylinder %d side %d", cyl, side);
                return false;
            }
            trk_bits[t] = nbits;
            trk_bytes[t] = tbytes;
            total += tbytes;
        }
    }
    Debug_printf("\nFloppy image: encoded %d cylinders x %d side(s) into %u bytes of GCR track data",
                 AppleGCRCodec::DISK35_CYLINDERS, num_sides, static_cast<unsigned>(total));
    return true;
}

mediatype_t MediaTypeFloppyImage::mount(FILE *f, uint32_t disksize)
{
    _media_fileh = f;
    floppy_emulation = true;
    optimal_bit_timing = AppleGCRCodec::DISK35_BIT_TIMING;

    if (!parse_header(disksize))
    {
        _media_fileh = nullptr;
        return MEDIATYPE_UNKNOWN;
    }

    Debug_printf("\nFloppy image: %luK %s-sided GCR, encoding tracks...",
                 (unsigned long)data_size / 1024, num_sides == 2 ? "double" : "single");

    if (!encode_all_tracks())
    {
        free_tracks();
        _media_fileh = nullptr;
        return MEDIATYPE_UNKNOWN;
    }

    // The whole disk now lives in RAM; the file is only touched again by writes.
    return MEDIATYPE_DSK;
}

success_is_true MediaTypeFloppyImage::write_sector(int cyl, int side, int sec, const uint8_t *in524)
{
    if (_media_fileh == nullptr || cyl < 0 || cyl >= AppleGCRCodec::DISK35_CYLINDERS
        || side < 0 || side >= num_sides)
        RETURN_ERROR_AS_FALSE();
    int nsec = AppleGCRCodec::disk35SectorsPerTrack(cyl);
    if (sec < 0 || sec >= nsec)
        RETURN_ERROR_AS_FALSE();

    uint32_t block = static_cast<uint32_t>(AppleGCRCodec::disk35SectorsBefore(cyl)) * num_sides
                     + static_cast<uint32_t>(side * nsec) + static_cast<uint32_t>(sec);

    if (fseek(_media_fileh, data_offset + block * AppleGCRCodec::DISK35_SECTOR_SIZE, SEEK_SET)
        || fwrite(in524 + AppleGCRCodec::DISK35_TAG_SIZE, 1, AppleGCRCodec::DISK35_SECTOR_SIZE,
                  _media_fileh)
               != AppleGCRCodec::DISK35_SECTOR_SIZE)
    {
        Debug_printf("\nFloppy image: write of block %lu failed", (unsigned long)block);
        RETURN_ERROR_AS_FALSE();
    }
    if (tag_offset)
    {
        if (fseek(_media_fileh, tag_offset + block * AppleGCRCodec::DISK35_TAG_SIZE, SEEK_SET)
            == 0)
            fwrite(in524, 1, AppleGCRCodec::DISK35_TAG_SIZE, _media_fileh);
    }
    fflush(_media_fileh);

    int t = cyl * 2 + side;
    if (trk_ptrs[t]
        && AppleGCRCodec::patchDisk35Sector(trk_ptrs[t], trk_bytes[t], cyl, format_byte, sec,
                                            in524)
               .is_error())
        Debug_printf("\nFloppy image: could not patch track %d sector %d", t, sec);
    Debug_printf("\nFloppy image: wrote C%d H%d S%d (block %lu)", cyl, side, sec, (unsigned long)block);
    RETURN_SUCCESS_AS_TRUE();
}

void MediaTypeFloppyImage::TrackFree::operator()(void *buffer) const
{
    TRACK_FREE(buffer);
}

// A sector without an address field before it is on the track under the head.
success_is_true MediaTypeFloppyImage::storeWritten(
    const AppleGCRCodec::Disk35WrittenSector &sector, int headCylinder, int headSide)
{
    int cyl = sector.cylinder >= 0 ? sector.cylinder : headCylinder;
    int side = sector.side >= 0 ? sector.side : headSide;
    if (num_sides == 1)
        side = 0; // a 400K disk has one side whatever the head-select line says
    if (sector.cylinder >= 0
        && (sector.cylinder != headCylinder || sector.side != headSide))
        Debug_printf("\nFloppy write: header says C%d H%d, head is at C%d H%d",
                     sector.cylinder, sector.side, headCylinder, headSide);
    if (sector.checksum.is_error())
    {
        Debug_printf("\nFloppy write: bad checksum for C%d H%d S%d, not stored", cyl, side,
                     sector.sector);
        RETURN_ERROR_AS_FALSE();
    }
    return write_sector(cyl, side, sector.sector, sector.data);
}

SectorWriteCount MediaTypeFloppyImage::writeCapture(const uint8_t *bits, uint32_t bitCount,
                                                    int headCylinder, int headSide)
{
    SectorWriteCount count;
    if (!_written)
        _written.reset(static_cast<AppleGCRCodec::Disk35WrittenSector *>(TRACK_ALLOC(
            sizeof(AppleGCRCodec::Disk35WrittenSector) * AppleGCRCodec::DISK35_MAX_SECTORS)));
    if (!_written)
        return count;

    int foundCount = AppleGCRCodec::decodeDisk35Write(bits, bitCount, _written.get(),
                                                      AppleGCRCodec::DISK35_MAX_SECTORS);
    if (foundCount == 0)
        Debug_printf("\nFloppy write: no data field found in capture");
    for (int idx = 0; idx < foundCount; idx++)
    {
        if (storeWritten(_written[idx], headCylinder, headSide).is_success())
            count.stored++;
        else
            count.failed++;
    }
    return count;
}

void MediaTypeFloppyImage::unmount()
{
    MediaType::unmount();
    free_tracks();
    _written.reset();
}

#endif // BUILD_MAC
