#ifdef BUILD_MAC
#ifndef MAC_DISK_DRIVE_H
#define MAC_DISK_DRIVE_H

#include <optional>

#include "FujiDiskDrive.h"
#include "disk/HD20Media.h"

// What the HD20 and the floppy share: the Pico drive number, the archive
// entry to mount, and what the web UI reads about the drive.
class MacDiskDrive : public FujiDiskDrive
{
protected:
  char _diskNum = '0';
  int _archiveEntry = 0;

public:
  struct NewDiskRequest {
    uint8_t hostSlot;
    uint8_t deviceSlot;
    char filename[MAX_FILENAME_LEN];
  };
  success_is_true write_blank(FILE *f, const NewDiskRequest &req) { RETURN_ERROR_AS_FALSE(); }

  void setDiskNumber(char num) { _diskNum = num; _devnum = num; }
  char diskNumber() { return _diskNum; }

  // Which disk image of an archive the next mount takes (1-based, 0 = the
  // first), and how many the mounted file holds
  void setArchiveEntry(int entry) { _archiveEntry = entry; }
  virtual int imageCount() const = 0;

  virtual uint32_t sizeInBlocks() const = 0;

  // Here, not in MacHD20 and macFloppy, only because fnHttpServiceParser::mac_slots_json()
  // reads Mac drive details it shouldn't know about (#2681)
  // What an HD20's volume header says; nullopt for the floppy or an empty drive
  virtual std::optional<MacVolumeInfo> volumeInfo() const { return std::nullopt; }
  // A floppy image the Mac can write sectors to, rather than a flux image
  virtual bool isSectorImage() const { return false; }
  int numSides() const { return _media != nullptr ? _media->sideCount() : 0; }

  // Activity totals for the web UI (HD20: blocks; floppy: tracks loaded, sectors written)
  volatile uint32_t actReads = 0;
  volatile uint32_t actWrites = 0;
  volatile uint32_t actErrors = 0;
  volatile uint32_t actStatus = 0;
};

#endif // MAC_DISK_DRIVE_H
#endif // BUILD_MAC
