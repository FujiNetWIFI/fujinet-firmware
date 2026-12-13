#ifdef BUILD_MAC
#include "MacDiskDrive.h"
#include "../../include/debug.h"

error_is_true MacDiskDrive::mount(fnFile *fileh, const char *filename, uint32_t disksize,
                                  disk_access_flags_t access_mode, fujiHost * /*host*/)
{
  if (_media != nullptr)
    unmount();

  _diskSizeInBlocks = disksize / 512;

  // Mounted before it is published: the bus task uses _media while an
  // archive is still being unpacked
  std::unique_ptr<MediaType> media(createMedia(MediaType::discover_mediatype(filename)));
  if (media == nullptr)
  {
    Debug_printf("\n'%s' cannot be mounted in slot %c\n", filename, _diskNum + 1);
    device_active = false;
    RETURN_ERROR_AS_TRUE();
  }
  media->set_readonly(!(access_mode & DISK_ACCESS_MODE_WRITE));

  if (media->mount(fileh, disksize) == MEDIATYPE_UNKNOWN)
  {
    Debug_printf("\nMount of '%s' failed\n", filename);
    device_active = false;
    RETURN_ERROR_AS_TRUE();
  }
  _media = std::move(media);
  device_active = true;
  mediaMounted();
  RETURN_SUCCESS_AS_FALSE();
}

#endif // BUILD_MAC
