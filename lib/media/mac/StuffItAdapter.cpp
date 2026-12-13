#ifdef BUILD_MAC
#include "StuffItAdapter.h"
#include "mediaTypeDCD.h"

error_is_true StuffItAdapter::attach()
{
  if (!matchExtension(_path, extensions).has_value() || readSize().is_error())
    RETURN_ERROR_AS_TRUE();
  _archive.set_readonly(_readOnly);
  if (_archive.mount(_fileh, _size) == MEDIATYPE_UNKNOWN)
    RETURN_ERROR_AS_TRUE();
  // The archive closed the file once it was unpacked
  _fileh = nullptr;
  _blockCount = _archive.num_blocks;

  const MediaTypeDCD *dcd = _archive.dcd();
  if (dcd != nullptr)
  {
    // The old HD20 media numbers its states in the same order
    _info.kind = static_cast<MacImageKind>(dcd->image_kind);
    _info.fileSystem = static_cast<MacFileSystem>(dcd->fs_kind);
    _info.boot = static_cast<MacBootState>(dcd->boot);
    _info.name = dcd->volume_name;
    _info.truncated = dcd->truncated;
  }
  RETURN_SUCCESS_AS_FALSE();
}

error_is_true StuffItAdapter::readBlock(uint32_t block, ByteBuffer &buffer)
{
  if (block >= blockCount())
    RETURN_ERROR_AS_TRUE();
  buffer.resize(MAC_BLOCK_SIZE);
  RETURN_ERROR_IF(_archive.read(block, buffer.data()));
}

error_is_true StuffItAdapter::writeBlock(uint32_t block, const ByteBuffer &buffer)
{
  if (_readOnly || buffer.size() != blockSize(block))
    RETURN_ERROR_AS_TRUE();
  // The old media takes a non-const buffer but only copies from it
  RETURN_ERROR_IF(_archive.write(block, const_cast<uint8_t *>(buffer.data())));
}

error_is_true StuffItAdapter::close()
{
  // The archive holds the only handle, to the unpacked image
  error_is_true flushed = _archive.flush();
  _archive.unmount();
  return flushed;
}

#endif // BUILD_MAC
