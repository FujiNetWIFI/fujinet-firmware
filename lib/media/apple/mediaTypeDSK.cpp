#ifdef BUILD_APPLE

#ifndef DEV_RELAY_SLIP
#include "esp_heap_caps.h"
#endif
#include "mediaTypeDSK.h"
#include "disk/AppleGCRCodec.h"
#include "../../include/debug.h"
#include <string.h>
#include <memory>


// #include <assert.h>
// #include <stdbool.h>
// #include <stdio.h>
// #include <stdint.h>
// #include <string.h>

#define BYTES_PER_TRACK 4096
#define BYTES_PER_SECTOR 256

static void serialise_track(TRK_bitstream *dest, const uint8_t *src, uint8_t track_number,
                            bool is_prodos)
{
    uint8_t physical[AppleGCRCodec::DISK2_SECTORS * AppleGCRCodec::DISK2_SECTOR_SIZE];
    for (int sector = 0; sector < AppleGCRCodec::DISK2_SECTORS; sector++)
    {
        // Where the file keeps the sector the head reaches in this position
        int stored = sector == 15 ? 15 : sector * (is_prodos ? 8 : 7) % 15;
        memcpy(&physical[sector * AppleGCRCodec::DISK2_SECTOR_SIZE],
               &src[stored * AppleGCRCodec::DISK2_SECTOR_SIZE],
               AppleGCRCodec::DISK2_SECTOR_SIZE);
    }
    dest->len_bits = AppleGCRCodec::encodeDisk2Track(dest->data, physical, track_number);
    dest->len_bytes = (dest->len_bits + 7) / 8;
}

error_is_true MediaTypeDSK::write_sector(int qtrack, int sector, uint8_t *buffer)
{
  size_t offset, size;
  size_t sectors_per_track = 16; // FIXME - what about 13 sector disks?
  int track = tmap[qtrack];
  const int phys2log[] = {0, 7, 14, 6, 13, 5, 12, 4, 11, 3, 10, 2, 9, 1, 8, 15};
  const int prodos[] = {0, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 15};


  if (_mediatype != MEDIATYPE_DO &&
      _mediatype != MEDIATYPE_DSK &&
      _mediatype != MEDIATYPE_PO) {
    Debug_printf("\r\nDon't know how to write sector");
    RETURN_ERROR_AS_TRUE();
  }

  if (track >= num_tracks)
    RETURN_ERROR_AS_TRUE();

  sector = phys2log[sector];
  if (_mediatype == MEDIATYPE_PO)
    sector = prodos[sector];

  Debug_printf("\r\nDSK writing track %i sector %i ", track, sector);

  offset = (track * sectors_per_track + sector) * BYTES_PER_SECTOR;
  if (fnio::fseek(_media_fileh, offset, SEEK_SET) != 0)
    RETURN_ERROR_AS_TRUE();
  size = fnio::fwrite(buffer, 1, BYTES_PER_SECTOR, _media_fileh);
  if (size != BYTES_PER_SECTOR)
    RETURN_ERROR_AS_TRUE();

  offset = track * sectors_per_track * BYTES_PER_SECTOR;
  if (fnio::fseek(_media_fileh, offset, SEEK_SET) != 0)
    RETURN_ERROR_AS_TRUE();

  size = sectors_per_track * BYTES_PER_SECTOR;
  std::unique_ptr<uint8_t, decltype(&free)> trackbuf(static_cast<uint8_t *>(malloc(size)), free);
  if (!trackbuf)
    RETURN_ERROR_AS_TRUE();

  offset = fnio::fread(trackbuf.get(), 1, size, _media_fileh);
  if (offset != size)
    RETURN_ERROR_AS_TRUE();

  offset = sector * BYTES_PER_SECTOR;
  memcpy(trackbuf.get() + offset, buffer, BYTES_PER_SECTOR);

  memset(trk_data[track], 0, BITSTREAM_ALLOC_SIZE(WOZ1_TRACK_LEN));
  serialise_track(trk_data[track], trackbuf.get(), track, _mediatype == MEDIATYPE_PO);

  RETURN_SUCCESS_AS_FALSE();
}

// Each sector's place on a track as encodeDisk2Track() lays it out:
// gap 1            = 16 * 10
// sector header    = 10 * 8          [D5 AA 96] + 4 + [DE AA EB]
// gap 2            = 7 * 10
// sector data      = (6 + 343) * 8   [D5 AA AD] + 343 + [DE AA EB]
// gap 3            = 16 * 10
// per sector bits  = 3102
constexpr size_t DISK2_TRACK_LEAD_BITS = 16 * 10;
constexpr size_t DISK2_SECTOR_BITS = 3102;
constexpr uint8_t DISK2_DATA_MARK[3] = {0xd5, 0xaa, 0xad};
constexpr uint8_t DISK2_EPILOGUE[3] = {0xde, 0xaa, 0xeb};
constexpr size_t DISK2_DATA_FIELD = sizeof(DISK2_DATA_MARK)
                                    + AppleGCRCodec::DISK2_ENCODED_SECTOR;

// Where the first mark with room bytes from its start lies, or count if none does
static size_t find_mark(const uint8_t *nibbles, size_t count, const uint8_t *mark,
                        size_t room)
{
  for (size_t position = 0; count > room && position <= count - room; position++)
    if (memcmp(&nibbles[position], mark, sizeof(DISK2_DATA_MARK)) == 0)
      return position;
  return count;
}

error_is_true MediaTypeDSK::writeNibbles(int quarterTrack, size_t trackBegin,
                                         const uint8_t *nibbles, size_t count)
{
  int sector = (trackBegin - DISK2_TRACK_LEAD_BITS) / DISK2_SECTOR_BITS;
  Debug_printf("\r\nDisk II write Qtrack/sector: %i/%i", quarterTrack, sector);

  size_t start = find_mark(nibbles, count, DISK2_DATA_MARK,
                           DISK2_DATA_FIELD + sizeof(DISK2_EPILOGUE));
  size_t end = find_mark(nibbles, count, DISK2_EPILOGUE, sizeof(DISK2_EPILOGUE));
  if (start == count || end == count || end - start != DISK2_DATA_FIELD)
  {
    Debug_printf(start == count && end != count ? "\r\nDisk II no prologue found"
                                                : "\r\nDisk II sector not found");
    RETURN_ERROR_AS_TRUE();
  }

  // Enough room to demap and de-xor
  uint8_t data[AppleGCRCodec::DISK2_ENCODED_SECTOR];
  if (AppleGCRCodec::decodeDisk2Sector(data, &nibbles[start + sizeof(DISK2_DATA_MARK)])
          .is_error())
    Debug_printf("\r\nDisk II checksum mismatch");
  // FIXME - is there another sector to decode?
  return write_sector(quarterTrack, sector, data);
}

mediatype_t MediaTypeDSK::mount(fnFile *f, uint32_t disksize)
{
    switch (disksize) {
        case 35 * BYTES_PER_TRACK:
        case 36 * BYTES_PER_TRACK:
        case 40 * BYTES_PER_TRACK:
            // 35, 36, and 40 tracks are supported (same as Applesauce)
            break;
        default:
            Debug_printf("\nMediaTypeDSK error: unsupported disk image size %ld", disksize);
            return MEDIATYPE_UNKNOWN;
    }

    diskiiemulation = true;
    num_tracks = disksize / BYTES_PER_TRACK;

    // allocated SPRAM
    const size_t dsk_image_size = num_tracks * BYTES_PER_TRACK;
#ifdef ESP_PLATFORM
    std::unique_ptr<uint8_t, decltype(&free)> dsk(
        static_cast<uint8_t *>(heap_caps_malloc(dsk_image_size, MALLOC_CAP_SPIRAM)), free);
#else
    std::unique_ptr<uint8_t, decltype(&free)> dsk(
        static_cast<uint8_t *>(malloc(dsk_image_size)), free);
#endif
    if (dsk == nullptr)
        return MEDIATYPE_UNKNOWN;
    if (fnio::fseek(f, 0, SEEK_SET) != 0)
        return MEDIATYPE_UNKNOWN;
    size_t bytes_read = fnio::fread(dsk.get(), 1, dsk_image_size, f);
    if (bytes_read != dsk_image_size)
        return MEDIATYPE_UNKNOWN;

    dsk2woz_info();
    dsk2woz_tmap();
    dsk2woz_tracks(dsk.get());
    _media_fileh = f;

    return MEDIATYPE_WOZ;
}

void MediaTypeDSK::dsk2woz_info()
{
    optimal_bit_timing = WOZ1_BIT_TIME; // 4 us
    num_blocks = WOZ1_NUM_BLKS; //WOZ1_TRACK_LEN / 512;
}

void MediaTypeDSK::dsk2woz_tmap()
{
    // This is a DSK conversion, so the TMAP table simply maps every
    // track that exists to:
    // (i) its integral position;
    // (ii) the quarter-track position before its integral position; and
    // (iii) the quarter-track position after its integral position.
    //
    // The remaining quarter-track position maps to nothing, which in
    // WOZ is indicated with a value of 255.

    // Let's start by filling the entire TMAP with empty tracks.
    memset(tmap, 0xff, 160);
    // Then we will add in the mappings.
    for(size_t c = 0; c < num_tracks; ++c)
    {
        size_t track_position = c << 2;
        if (c > 0)
            tmap[track_position - 1] = c;
        tmap[track_position] = tmap[track_position + 1] = c;
    }
#ifdef DEBUG
    Debug_printf("\nTrack, Index");
    for (int i = 0; i < MAX_TRACKS; i++)
        Debug_printf("\n%d/4, %d", i, tmap[i]);
#endif
}

error_is_true MediaTypeDSK::dsk2woz_tracks(uint8_t *dsk)
{    // depend upon little endian-ness

    // woz1 track data organized as:
    // Offset   Size        Name            Usage
    // +0       6646 bytes  Bitstream       The bitstream data padded out to 6646 bytes
    // +6646    uint16      Bytes Used      The actual byte count for the bitstream.
    // +6648    uint16      Bit Count       The number of bits in the bitstream.
    // +6650    uint16      Splice Point    Index of first bit after track splice (write hint). If no splice information is provided, then will be 0xFFFF.
    // +6652    uint8       Splice Nibble   Nibble value to use for splice (write hint).
    // +6653    uint8       Splice Bit Count    Bit count of splice nibble (write hint).
    // +6654    uint16      Reserved for future use.

    // Debug_printf("\nStart Block, Block Count, Bit Count");

    Debug_printf("\nMediaTypeDSK is_prodos: %s", _mediatype == MEDIATYPE_PO ? "Y" : "N");

    // TODO: adapt this to that
    // Write out all tracks.
    for (size_t c = 0; c < num_tracks; c++)
    {
#ifdef ESP_PLATFORM
        TRK_bitstream *bitstream = (TRK_bitstream *) heap_caps_malloc(BITSTREAM_ALLOC_SIZE(WOZ1_TRACK_LEN), MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM);
#else
        TRK_bitstream *bitstream = (TRK_bitstream *)malloc(BITSTREAM_ALLOC_SIZE(WOZ1_TRACK_LEN));
#endif
        if (bitstream != nullptr)
        {
            trk_data[c] = bitstream;
            memset(bitstream, 0, BITSTREAM_ALLOC_SIZE(WOZ1_TRACK_LEN));
            serialise_track(bitstream, &dsk[c * 16 * 256], c, _mediatype == MEDIATYPE_PO);
                        bitstream->len_blocks = (bitstream->len_bytes + 511) / 512; //  WOZ1_NUM_BLKS;
            Debug_printf("\nStored %d bytes containing %d bits of track %d into location %lx", bitstream->len_bytes, bitstream->len_bits, c, trk_data[c]);
            Debug_printf(" -- %02x %02x %02x %02x %02x", bitstream->data[0], bitstream->data[1], bitstream->data[2], bitstream->data[3], bitstream->data[4] );
        }
        else
        {
            Debug_printf("\nNo RAM allocated!");
            RETURN_ERROR_AS_TRUE();
            }
    }
    RETURN_SUCCESS_AS_FALSE();
}

#endif // BUILD_APPLE
