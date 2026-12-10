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

error_is_true iwmDisk2::mount(fnFile *fileh, const char *filename, uint32_t disksize,
                              disk_access_flags_t access_mode, fujiHost * /*host*/)
{
  Debug_printf("disk MOUNT %s\n", filename);

  unmount();

  mediatype_t disk_type = MediaType::discover_mediatype(fileh, filename, disksize,
                                                        MEDIATYPE_UNKNOWN);

  mediatype_t mt = MEDIATYPE_UNKNOWN;

  switch (disk_type)
    {
    case MEDIATYPE_WOZ:
        Debug_printf("\nMounting Media Type WOZ");
        device_active = true;
        _wozMedia = std::make_unique<MediaTypeWOZ>();
        mt = _wozMedia->mount(fileh, disksize);
        break;
    case MEDIATYPE_2MG:
        disk_type = MEDIATYPE_PO; // Disk II serves a 2MG as PO, as it always has
        [[fallthrough]];
    case MEDIATYPE_DO:
    case MEDIATYPE_PO:
        Debug_printf("\nMounting Media Type DSK");
        device_active = true;
        _wozMedia = std::make_unique<MediaTypeDSK>();
        _wozMedia->_mediatype = disk_type;
        mt = _wozMedia->mount(fileh, disksize);
        break;
    default:
        Debug_printf("\r\nUnsupported Media Type for DiskII");
        mt = MEDIATYPE_UNKNOWN;
        break;
    }

    if (mt != MEDIATYPE_WOZ) {
        Debug_printf("\nMedia Type UNKNOWN - no mount in disk2.cpp");
        device_active = false;
        _wozMedia.reset();
        is_config_device = false;
        RETURN_ERROR_AS_TRUE();
    }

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
    else if (track_pos > MAX_TRACKS-1)
    {
      track_pos = MAX_TRACKS-1;
    }
    oldphases = newphases;
  }
  RETURN_SUCCESS_IF(delta != 0);
}

void iwmDisk2::unmount()
{
  retire_media();
  if (_wozMedia != nullptr)
  {
    std::unique_ptr<MediaTypeWOZ> media = std::move(_wozMedia);
    if (device_active)
      switched = true;
    device_active = false;
    media->unmount();
    is_config_device = false;
    readonly = true;
  }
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
  if (_wozMedia == nullptr)
    return;

  // should only copy track data over if it's changed
  assert(old_pos >= 0 && old_pos < MAX_TRACKS);
  assert(track_pos >= 0 && track_pos < MAX_TRACKS);
  if ((_wozMedia->trackmap(old_pos) == _wozMedia->trackmap(track_pos)) && indicator)
    return;

#ifndef DEV_RELAY_SLIP
  // need to tell diskii_xface the number of bits in the track
  // and where the track data is located so it can convert it
  if (_wozMedia->trackmap(track_pos) != 255)
  {
    TRK_bitstream *bitstream = _wozMedia->get_track(track_pos);
    diskii_xface.copy_track(
        bitstream->data,
        bitstream->len_bytes,
        bitstream->len_bits,
        NS_PER_BIT_TIME * _wozMedia->optimal_bit_timing);
  }
  else
    diskii_xface.copy_track(
        nullptr,
        BLANK_TRACK_LEN,
        BLANK_TRACK_LEN * 8,
        NS_PER_BIT_TIME * _wozMedia->optimal_bit_timing);
#endif // !SLIP
  // Since the empty track has no data, and therefore no length, using a fake length of 51,200 bits (6400 bytes) works very well.
}

error_is_true iwmDisk2::writeNibbles(int quarterTrack, size_t trackBegin,
                                     const uint8_t *nibbles, size_t count)
{
  RETURN_ERROR_IF(_wozMedia == nullptr);
  return _wozMedia->writeNibbles(quarterTrack, trackBegin, nibbles, count);
}

#endif /* !SLIP */
#endif /* BUILD_APPLE */
