#ifdef BUILD_APPLE
#ifndef DEV_RELAY_SLIP

#include "disk2.h"

#include "fnSystem.h"
#include "fujiDevice.h"
#ifdef ESP_PLATFORM
#include "fnHardwareTimer.h"
#endif

#include "compat_esp.h" // empty IRAM_ATTR macro for FujiNet-PC

#define NS_PER_BIT_TIME 125
#define BLANK_TRACK_LEN 6400
// The head steps a quarter track at a time across 40 tracks
constexpr int DISK2_QUARTER_TRACKS = 160;

const int8_t phase2seq[16] = {-1, 0, 2, 1, 4, -1, 3, -1, 6, 7, -1, -1, 5, -1, -1, -1};
const int8_t seq2steps[8] = {0, 1, 2, 3, 0, -3, -2, -1};

iwmDisk2::~iwmDisk2()
{
}

iwmDisk2::iwmDisk2()
{
  track_pos = 80;
  old_pos = 0;
  oldphases = 0;
  Debug_printf("\nNew Disk ][ object");
  device_active = false;
}

void iwmDisk2::init()
{
  track_pos = 80;
  old_pos = 0;
  oldphases = 0;
  device_active = false;
}

error_is_true iwmDisk2::mount(fnFile *fileh, const char *filename, uint32_t /*disksize*/,
                              disk_access_flags_t access_mode, fujiHost *host)
{
  Debug_printf("disk MOUNT %s\n", filename);

  unmount();

  _media = Formats::open<FluxMedia>(filename, fileh, host,
                                    !(access_mode & DISK_ACCESS_MODE_WRITE));
  if (_media == nullptr)
  {
    Debug_printf("\nUnsupported Media Type for DiskII");
    device_active = false;
    is_config_device = false;
    RETURN_ERROR_AS_TRUE();
  }

  device_active = true;
  _media_ready = true;
  change_track(0); // initialize spi buffer
  if (access_mode & DISK_ACCESS_MODE_WRITE)
    readonly = false;

  RETURN_SUCCESS_AS_FALSE();
}

error_is_true iwmDisk2::write_blank(fnFile *f, uint16_t sectorSize, uint16_t numSectors)
{
  RETURN_ERROR_AS_TRUE();
}

bool IRAM_ATTR iwmDisk2::phases_valid(uint8_t phases)
{
  return (phase2seq[phases] != -1);
}

success_is_true IRAM_ATTR iwmDisk2::move_head()
{
  int delta = 0;
  uint8_t newphases = smartport.iwm_phase_vector(); // could access through IWM instead
  if (phases_valid(newphases))
  {
    int idx = (phase2seq[newphases] - phase2seq[oldphases] + 8) % 8;
    delta = seq2steps[idx];

    old_pos = track_pos;
    track_pos += delta;
    if (track_pos < 0)
    {
      track_pos = 0;
    }
    else if (track_pos > DISK2_QUARTER_TRACKS-1)
    {
      track_pos = DISK2_QUARTER_TRACKS-1;
    }
    oldphases = newphases;
  }
  RETURN_SUCCESS_IF(delta != 0);
}

void iwmDisk2::unmount()
{
  retire_media();
  iwmDisk::unmount();
}

// Stops new change_track() uses of the media, then waits out the ones in flight (the head-step ISR
// runs on the other core)
void iwmDisk2::retire_media()
{
  _media_ready = false;
  while (_media_users != 0)
  {
  }
}

void IRAM_ATTR iwmDisk2::change_track(int indicator)
{
  ++_media_users;
  if (_media_ready)
    copy_track_from_media(indicator);
  --_media_users;
}

void IRAM_ATTR iwmDisk2::copy_track_from_media(int indicator)
{
  if (!device_active)
    return;

  if ((old_pos == track_pos) && indicator) // indicator=0 - always copy track, used for swapping drives
    return;

  // The head can still step after an eject has freed the media
  if (_media == nullptr)
    return;

  // should only copy track data over if it's changed
  assert(old_pos >= 0 && old_pos < DISK2_QUARTER_TRACKS);
  assert(track_pos >= 0 && track_pos < DISK2_QUARTER_TRACKS);
  const FluxTrack *track = d2Media().track(track_pos, 0);
  if (d2Media().track(old_pos, 0) == track && indicator)
    return;

  int bitPeriod = NS_PER_BIT_TIME * d2Media().bitTiming();
  if (track != nullptr)
    diskii_xface.copy_track(track->bits, (track->bitCount + 7) / 8, track->bitCount,
                            bitPeriod);
  else
    // An empty track has no length, and a fake 51,200 bits works very well
    diskii_xface.copy_track(nullptr, BLANK_TRACK_LEN, BLANK_TRACK_LEN * 8, bitPeriod);
}

error_is_true iwmDisk2::writeBits(int quarterTrack, uint32_t startBit, const uint8_t *bits,
                                  uint32_t bitCount)
{
  RETURN_ERROR_IF(_media == nullptr);
  return d2Media().writeBits(static_cast<uint8_t>(quarterTrack), 0, startBit, bits, bitCount);
}

#endif /* !SLIP */
#endif /* BUILD_APPLE */
