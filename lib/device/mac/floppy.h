#ifdef BUILD_MAC
#ifndef MAC_FLOPPY_H
#define MAC_FLOPPY_H

#include "MacDiskDrive.h"
#include "MediaFormats.h"
#include "disk/DiskCopy42Media.h"
#include "disk/Disk35Xlate.h"
#include "disk/MOOFMedia.h"
#include "disk/StuffItAdapter.h"
#include "mediatype.h"

/*
// drive state bits
#define STAT_DIRTN   0b0000
#define STAT_STEP    0b0001
#define STAT_MOTORON 0b0010
#define STAT_EJECT   0b0011
#define STAT_DATAHD0 0b0100
        not assigned 0b0101
#define STAT_SS      0b0110
#define STAT_DRVIN   0b0111
#define STAT_CSTIN   0b1000
#define STAT_WRTPRT  0b1001
#define STAT_TKO     0b1010
#define STAT_TACH    0b1011
#define STAT_DATAHD1 0b1100
        not assigned 0b1101
#define STAT_READY   0b1110
#define STAT_REVISED 0b1111
 */

// The 800K GCR floppy drive
class macFloppy : public MacDiskDrive
{
protected:
  bool enabled = false;
  int track_pos = 0;
  int old_pos = 0;
  int head_dir = 1;

  // write capture from the Pico: raw IWM write bits, one frame per write
  uint8_t *_wcap = nullptr;
  size_t _wcap_len = 0;
  int _wcap_side = 0;
  bool _wcap_active = false;
  bool _wcap_overflow = false;
  void reload_track_buffers();
  void insert_floppy();

  // The Pico was told a disk is in ('s'/'d'), so unmount() may send 'r'
  bool _disk_inserted = false;

  FluxMedia &flux() const { return static_cast<FluxMedia &>(*_media); }
  // The mounted block image's translator, or nullptr for a flux image
  Disk35Translator *translator() const
  {
    return dynamic_cast<Disk35Translator *>(_media.get());
  }

public:
  // A bare volume is anything with its names, so it comes last
  using BlockFormats = MediaFormats<MEDIATYPE_UNKNOWN,
                                    MediaFormat<DiskCopy42Media, MEDIATYPE_DC42>,
                                    MediaFormat<StuffItAdapter, MEDIATYPE_SIT>,
                                    MediaFormat<HD20Media, MEDIATYPE_DSK>>;
  using FluxFormats = MediaFormats<MEDIATYPE_UNKNOWN, MediaFormat<MOOFMedia, MEDIATYPE_MOOF>>;
  using Formats = JoinedMediaFormats<FluxFormats,
                                     MediaFormats<MEDIATYPE_UNKNOWN,
                                                  MediaFormat<Disk35Xlate<BlockFormats>,
                                                              MEDIATYPE_DSK>>>;

  macFloppy() {};
  ~macFloppy() {};

  error_is_true mount(fnFile *fileh, const char *filename, uint32_t disksize,
                      disk_access_flags_t access_mode, fujiHost *host = nullptr) override;
  void unmount() override;
  uint32_t sizeInBlocks() const override;
  bool isSectorImage() const override { return translator() != nullptr; }
  int get_track_pos() { return track_pos; };
  void set_dir(int d) { head_dir = d; }
  int step();
  void change_track(int side);
  void update_track_buffers();
  void write_capture_data(const uint8_t *p, size_t n);
  void write_capture_end();

  volatile bool actSpinning = false;

  void shutdown() override {};
};

#endif // MAC_FLOPPY_H
#endif // BUILD_MAC

#if 0
#ifndef DISK2_H
#define DISK2_H

#include "bus.h"
#include "../media/media.h"

class iwmDisk2 : public iwmDevice
{

protected:
    MediaType *_media = nullptr;

    // unused because not a smartport device
    void send_status_reply_packet() override{};
    void send_extended_status_reply_packet() override{};
    void send_status_dib_reply_packet() override{};
    void send_extended_status_dib_reply_packet() override{};
    void process(iwm_decoded_cmd_t cmd) override{};
    void iwm_readblock(iwm_decoded_cmd_t cmd) override{};
    void iwm_writeblock(iwm_decoded_cmd_t cmd) override{};

    void shutdown() override;
    char disk_num;
    bool enabled;
    int track_pos;
    int old_pos;
    uint8_t oldphases;

public:
    iwmDisk2();
    void init();
    mediatype_t mount(FILE *f, mediatype_t disk_type = MEDIATYPE_UNKNOWN);
    void unmount();
    bool write_blank(FILE *f, uint16_t sectorSize, uint16_t numSectors);
    int get_track_pos() { return track_pos; };
    bool phases_valid(uint8_t phases);
    bool move_head();
    void change_track(int indicator);

    // void set_disk_number(char c) { disk_num = c; }
    // char get_disk_number() { return disk_num; };
    mediatype_t disktype() { return _media == nullptr ? MEDIATYPE_UNKNOWN : _media->_mediatype; };

    ~iwmDisk2();
};

#endif
#endif /* BUILD_APPLE */
