#ifdef BUILD_MAC
#ifndef MAC_DISK_DRIVE_H
#define MAC_DISK_DRIVE_H

#include "FujiDiskDrive.h"
#include "../../media/mac/mediaTypeDCD.h"

// What the HD20 and the floppy share: the Pico drive number, the archive
// entry to mount, and what the web UI reads about the drive.
class MacDiskDrive : public FujiDiskDrive
{
protected:
  char _diskNum = '0';
  int _archiveEntry = 0;
  uint32_t _diskSizeInBlocks = 0;

  // The media for an image of type, or nullptr if it doesn't fit this drive
  virtual MediaType *createMedia(mediatype_t type) = 0;
  // Finishes a mount once mount() has published the media
  virtual void mediaMounted() = 0;

public:
  error_is_true mount(fnFile *fileh, const char *filename, uint32_t disksize,
                      disk_access_flags_t access_mode, fujiHost *host = nullptr) override;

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
  int imageCount() { return _media != nullptr ? _media->image_count() : 0; }

  bool isSectorImage() { return _media != nullptr && _media->accepts_sector_writes(); }
  int numSides() { return _media != nullptr ? _media->num_sides : 0; }
  uint32_t sizeInBlocks() { return _media != nullptr ? _diskSizeInBlocks : 0; }
  const MediaTypeDCD *dcdMedia() { return _media != nullptr ? _media->dcd() : nullptr; }

  // Activity totals for the web UI (HD20: blocks; floppy: tracks loaded, sectors written)
  volatile uint32_t actReads = 0;
  volatile uint32_t actWrites = 0;
  volatile uint32_t actErrors = 0;
  volatile uint32_t actStatus = 0;
};

#endif // MAC_DISK_DRIVE_H
#endif // BUILD_MAC
