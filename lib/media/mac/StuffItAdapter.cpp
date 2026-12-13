#ifdef BUILD_MAC
#include "StuffItAdapter.h"

error_is_true StuffItAdapter::attach()
{
  if (!matchExtension(_path, extensions).has_value())
    RETURN_ERROR_AS_TRUE();

  fnFile *archive = _fileh;
  _fileh = _archive.unpack(archive);
  if (_fileh != nullptr && attachVolume().is_success())
  {
    // The image in PSRAM replaces the archive file
    fnio::fclose(archive);
    RETURN_SUCCESS_AS_FALSE();
  }

  // A failed open leaves the archive to the caller
  if (_fileh != nullptr)
    fnio::fclose(_fileh);
  _fileh = archive;
  RETURN_ERROR_AS_TRUE();
}

#endif // BUILD_MAC
