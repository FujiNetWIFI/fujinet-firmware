#ifdef BUILD_MAC
#ifndef LEGACY_FLOPPY_ADAPTER_H
#define LEGACY_FLOPPY_ADAPTER_H

#include <memory>

#include "disk/DiskMedia.h"
#include "mediaTypeMOOF.h"

// The floppy's media, an old MediaType, held as the DiskMedia the drive
// takes until the floppy moves to FluxMedia
class LegacyFloppyAdapter : public DiskMedia
{
public:
  // image is mounted already and owns its file
  LegacyFloppyAdapter(const std::string &path, std::unique_ptr<MediaType> image)
    : DiskMedia(path, nullptr), _image(std::move(image)) {}

  uint8_t sideCount() const override { return _image->num_sides; }
  // MediaType numbers tracks cylinder * 2 + side
  uint16_t cylinderCount() const override { return MAX_TRACKS / 2; }
  bool isReadOnly() const override { return _image->isReadOnly(); }
  error_is_true close() override;

  MediaType &image() const { return *_image; }

protected:
  // Never called: the image is mounted before it is wrapped
  error_is_true attach() override { RETURN_SUCCESS_AS_FALSE(); }

private:
  std::unique_ptr<MediaType> _image;
};

#endif // LEGACY_FLOPPY_ADAPTER_H
#endif // BUILD_MAC
