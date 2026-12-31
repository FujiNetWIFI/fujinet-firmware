#ifdef BUILD_MAC
#ifndef MAC_HD20_H
#define MAC_HD20_H

#include "MacDiskDrive.h"
#include "MediaFormats.h"
#include "disk/DiskCopy42Media.h"
#include "disk/MacDriveMedia.h"
#include "disk/StuffItAdapter.h"
#include "mediatype.h"

// An HD20 hard disk, which the Mac reaches through the DCD protocol
class MacHD20 : public MacDiskDrive
{
public:
  // A bare volume is anything with its names, so it comes last
  using Formats = MediaFormats<MEDIATYPE_UNKNOWN,
                               MediaFormat<DiskCopy42Media, MEDIATYPE_DC42>,
                               MediaFormat<MacDriveMedia, MEDIATYPE_DSK>,
                               MediaFormat<StuffItAdapter, MEDIATYPE_SIT>,
                               MediaFormat<HD20Media, MEDIATYPE_DSK>>;

protected:
  HD20Media &volume() const { return static_cast<HD20Media &>(*_media); }
  void dcdStatus(uint8_t *buffer);

public:
  error_is_true mount(fnFile *fileh, const char *filename, uint32_t disksize,
                      disk_access_flags_t access_mode, fujiHost *host = nullptr) override;
  void unmount() override;
  // How many disk images the mounted file holds, for macFuji to fan an archive out
  int imageCount() const;
  // Drive images show only their HFS partition, and DC42 images drop their header
  uint32_t sizeInBlocks() const override
  {
    return _media != nullptr ? volume().blockCount() : 0;
  }
  std::optional<MacVolumeInfo> volumeInfo() const override;

  void shutdown() override {}
  void process(mac_cmd_t cmd) override;
};

#endif // MAC_HD20_H
#endif // BUILD_MAC
