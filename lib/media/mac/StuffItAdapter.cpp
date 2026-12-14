#ifdef BUILD_MAC
#include "StuffItAdapter.h"
#include "disk/DiskCopy42Media.h"
#include "disk/MacDriveMedia.h"

// The image's container goes by its contents: the archive already decided the
// entry is a disk image, so its name isn't checked.
template <typename Container>
std::unique_ptr<HD20Media> StuffItAdapter::openAs(fnFile *image)
{
  std::unique_ptr<HD20Media> media =
      std::make_unique<Container>(_path, image, nullptr, _readOnly, 0);
  if (fnio::fseek(image, 0, SEEK_SET) == 0 && media->attachVolume().is_success())
    return media;
  _takeHandle(*media);
  return nullptr;
}

error_is_true StuffItAdapter::attach()
{
  if (!matchExtension(_path, extensions).has_value())
    RETURN_ERROR_AS_TRUE();

  fnFile *image = _archive.unpack(_fileh);
  if (image == nullptr)
    RETURN_ERROR_AS_TRUE();

  _backingMedia = openAs<DiskCopy42Media>(image);
  if (_backingMedia == nullptr)
    _backingMedia = openAs<MacDriveMedia>(image);
  if (_backingMedia == nullptr)
    _backingMedia = openAs<HD20Media>(image);
  if (_backingMedia == nullptr)
  {
    // A failed open leaves the archive to the caller
    fnio::fclose(image);
    RETURN_ERROR_AS_TRUE();
  }

  // The image in PSRAM replaces the archive file
  fnio::fclose(_fileh);
  _fileh = nullptr;
  _blockCount = _backingMedia->blockCount();
  _info = _backingMedia->volumeInfo();
  RETURN_SUCCESS_AS_FALSE();
}

error_is_true StuffItAdapter::readBlock(uint32_t block, ByteBuffer &buffer)
{
  return _backingMedia->readBlock(block, buffer);
}

error_is_true StuffItAdapter::writeBlock(uint32_t block, const ByteBuffer &buffer)
{
  return _backingMedia->writeBlock(block, buffer);
}

error_is_true StuffItAdapter::readTags(uint32_t block, ByteBuffer &tags)
{
  return _backingMedia->readTags(block, tags);
}

error_is_true StuffItAdapter::writeTags(uint32_t block, const ByteBuffer &tags)
{
  return _backingMedia->writeTags(block, tags);
}

error_is_true StuffItAdapter::close()
{
  if (_backingMedia == nullptr)
    RETURN_ERROR_AS_TRUE();
  return _backingMedia->close();
}

#endif // BUILD_MAC
