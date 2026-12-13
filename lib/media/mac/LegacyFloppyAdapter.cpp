#ifdef BUILD_MAC
#include "LegacyFloppyAdapter.h"

error_is_true LegacyFloppyAdapter::close()
{
  // The image holds the only handle
  _image->unmount();
  RETURN_SUCCESS_AS_FALSE();
}

#endif // BUILD_MAC
