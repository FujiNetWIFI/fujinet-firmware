#ifdef BUILD_MAC
#include "floppy.h"
#include "../../media/mac/mediaTypeSIT.h"
#include <esp_heap_caps.h>
#include "../bus/mac/mac_ll.h"
#include "../../include/debug.h"
#include <cstring>

#define NS_PER_BIT_TIME 125
#define BLANK_TRACK_LEN 6400

error_is_true macFloppy::mount(fnFile *fileh, const char *filename, uint32_t disksize,
                               disk_access_flags_t access_mode, fujiHost * /*host*/)
{
  if (_media != nullptr)
    unmount();

  // Mounted before it is published: the bus task uses _media while an
  // archive is still being unpacked
  mediatype_t type = MediaType::discover_mediatype(filename);
  std::unique_ptr<MediaType> image((type == MEDIATYPE_SIT)
                                   ? new MediaTypeSIT(true, _archiveEntry)
                                   : MediaType::create(type, true));
  if (image != nullptr)
    image->set_readonly(!(access_mode & DISK_ACCESS_MODE_WRITE));
  if (image == nullptr || image->mount(fileh, disksize) == MEDIATYPE_UNKNOWN)
  {
    Debug_printf("\nMount of '%s' in the floppy drive failed\n", filename);
    RETURN_ERROR_AS_TRUE();
  }
  _diskSizeInBlocks = disksize / 512;
  _media = std::make_unique<LegacyFloppyAdapter>(filename, std::move(image));
  device_active = true;
  insert_floppy();
  RETURN_SUCCESS_AS_FALSE();
}

// Tell the Pico a disk is in the floppy drive
void macFloppy::insert_floppy()
{
  _wcap_active = false;
  _wcap_len = 0;
  track_pos = 0;
  old_pos = 2;     // make different to force change_track buffer copy
  change_track(0); // initialize rmt buffer
  change_track(1); // initialize rmt buffer
  switch (image().num_sides)
  {
  case 1:
    SYSTEM_BUS.write((uint8_t)'s');
    SYSTEM_BUS.write((uint8_t)(track_pos | 128));
    _disk_inserted = true;
    break;
  case 2:
    SYSTEM_BUS.write((uint8_t)'d');
    SYSTEM_BUS.write((uint8_t)(track_pos | 128));
    _disk_inserted = true;
    break;
  default:
    break;
  }
  // media that takes sector writes is writable when mounted read/write;
  // MOOFs and read-only mounts stay write protected on the Pico
  bool writable = image().accepts_sector_writes() && !isReadOnly();
  SYSTEM_BUS.write(static_cast<uint8_t>(writable ? 'u' : 'l'));
}

// void macFloppy::init()
// {
//   track_pos = 80;
//   old_pos = 0;
//   device_active = false;
// }

/* MCI/DCD signals

 * 800 KB GCR Drive
CA2         CA1     CA0     SEL     RD Output       PIO
Low         Low     Low     Low     !DIRTN          latch
Low         Low     Low     High          !CSTIN          latch
Low         Low     High          Low       !STEP           latch
Low         Low     High          High    !WRPROT         latch
Low         High          Low       Low     !MOTORON        latch
Low         High    Low     High    !TK0            latch
Low         High          High    Low       SWITCHED        latch
Low         High          High    High    !TACH           tach
High      Low       Low     Low     RDDATA0         echo
High      Low       Low     High          RDDATA1         echo
High      Low       High          Low       SUPERDRIVE      latch
High      Low       High          High    +               latch
High      High    Low       Low     SIDES           latch
High      High    Low       High          !READY          latch
High      High    High    Low       !DRVIN          latch
High      High    High    High    REVISED         latch
+ TODO

Signal Descriptions
Signal Name     Description
!DIRTN        Step direction; low=toward center (+), high=toward rim (-)
!CSTIN        Low when disk is present
!STEP           Low when track step has been requested
!WRPROT       Low when disk is write protected or not inserted
!MOTORON            Low when drive motor is on
!TK0            Low when head is over track 0 (outermost track)
SWITCHED            High when disk has been changed since signal was last cleared
!TACH           Tachometer; frequency reflects drive speed in RPM
INDEX           Pulses high for ~2 ms once per rotation
RDDATA0       Signal from bottom head; falling edge indicates flux transition
RDDATA1       Signal from top head; falling edge indicates flux transition
SUPERDRIVE        High when a Superdrive (FDHD) is present
MFMMODE       High when drive is in MFM mode
SIDES           High when drive has a top head in addition to a bottom head
!READY        Low when motor is at proper speed and head is ready to step
!DRVIN        Low when drive is installed
REVISED       High for double-sided double-density drives, low for single-sided double-density drives
PRESENT/!HD       High when a double-density (not high-density) disk is present on a high-density drive
DCDDATA       Communication channel from DCD device to Macintosh
!HSHK           Low when DCD device is ready to receive or wishes to send

*/

void macFloppy::unmount()
{
  if (_media != nullptr)
  {
    _media->close();
    _media.reset();
  }

  // only once, and only if the Pico was told a disk was inserted
  if (_disk_inserted)
  {
    floppy_ll.stop();
    SYSTEM_BUS.write(static_cast<uint8_t>('r'));
    _disk_inserted = false;
  }
  device_active = false;
}

int IRAM_ATTR macFloppy::step()
{
  // done - todo: move head by 2 steps (keep on even track numbers) for side 0 of disk
  // done - todo: change_track() should copy both even and odd tracks from SPRAM to DRAM
  // todo: the next_bit() should pick from even or odd track buffer based on HDSEL

  if (!device_active)
    return -1;

  old_pos = track_pos;
  track_pos += 2 * head_dir;
  if (track_pos < 0)
  {
    track_pos = 0;
  }
  else if (track_pos > MAX_TRACKS - 2)
  {
    track_pos = MAX_TRACKS - 2;
  }
  // change_track(0);
  // change_track(1);
  return (track_pos / 2);
}

void macFloppy::update_track_buffers()
{
  if (device_active && _media != nullptr)
    actReads = actReads + 1;
  change_track(0);
  change_track(1);
}

// copy the current cylinder into the RMT buffers unconditionally (after a
// sector of it was rewritten)
void macFloppy::reload_track_buffers()
{
  if (!device_active || _media == nullptr)
    return;
  for (int side = 0; side < 2; side++)
  {
    int tp = track_pos + ((image().num_sides == 1) ? 0 : side);
    if (image().trackmap(tp) != MediaType::NO_TRACK)
      floppy_ll.copy_track(image().get_track(tp), side, image().track_len(tp),
                           image().num_bits(tp), NS_PER_BIT_TIME * image().optimal_bit_timing);
  }
}

#define WCAP_BYTES 16384 // 131072 bits: more than the longest track (74432 bits)

void macFloppy::write_capture_data(const uint8_t *p, size_t n)
{
  if (!_wcap_active)
  {
    if (_wcap == nullptr)
    {
      _wcap = (uint8_t *)heap_caps_malloc(WCAP_BYTES, MALLOC_CAP_8BIT | MALLOC_CAP_SPIRAM);
      if (_wcap == nullptr)
      {
        Debug_printf("\nFloppy write: no memory for capture buffer");
        return;
      }
    }
    _wcap_active = true;
    _wcap_overflow = false;
    _wcap_len = 0;
    _wcap_side = floppy_ll.mac_headsel_val() ? 1 : 0; // SEL is steady through a write
  }
  if (_wcap_len + n > WCAP_BYTES)
  {
    _wcap_overflow = true;
    n = WCAP_BYTES - _wcap_len;
  }
  memcpy(_wcap + _wcap_len, p, n);
  _wcap_len += n;
}

void macFloppy::write_capture_end()
{
  if (!_wcap_active)
    return;
  _wcap_active = false;

  Debug_printf("\nFloppy write: %u bytes captured at cyl %d side %d%s", (unsigned)_wcap_len,
               track_pos / 2, _wcap_side, _wcap_overflow ? " (overflow)" : "");

  if (_media == nullptr || !image().accepts_sector_writes() || isReadOnly())
  {
    Debug_printf("\nFloppy write: ignored (%s)",
                 _media == nullptr                   ? "no disk"
                 : !image().accepts_sector_writes() ? "not a sector image"
                                                     : "read-only mount");
    return;
  }

  SectorWriteCount count =
      image().writeCapture(_wcap, _wcap_len * 8, track_pos / 2, _wcap_side);
  actWrites += count.stored;
  actErrors += count.failed;
  if (count.stored > 0)
    reload_track_buffers();
}

void IRAM_ATTR macFloppy::change_track(int side)
{
  if (!device_active || _media == nullptr)
    return;

  // a single-sided disk serves its one track whichever head is selected
  int ds = (image().num_sides == 1) ? 0 : side;
  int tp = track_pos + ds;
  int op = old_pos + ds;

  if (op == tp)
    return;

  // should only copy track data over if it's changed
  if (image().trackmap(op) == image().trackmap(tp))
    return;

  // need to tell diskii_xface the number of bits in the track
  // and where the track data is located so it can convert it
  if (image().trackmap(tp) != MediaType::NO_TRACK)
    floppy_ll.copy_track(
        image().get_track(tp),
        side,
        image().track_len(tp),
        image().num_bits(tp),
        NS_PER_BIT_TIME * image().optimal_bit_timing);
  else
    floppy_ll.copy_track(
        nullptr,
        side,
        BLANK_TRACK_LEN,
        BLANK_TRACK_LEN * 8,
        NS_PER_BIT_TIME * image().optimal_bit_timing);
  // Since the empty track has no data, and therefore no length, using a fake length of 51,200 bits (6400 bytes) works very well.
}

#endif // BUILD_MAC
