#include "bus.h"

#include "../charset/transcoder.h"

void SystemBusBase::setDeviceEnabled(fujiDeviceID_t device_id, bool enabled)
{
    virtualDevice *device = _daisyChain.deviceWithFujiID(device_id);
    if (device)
        device->device_active = enabled;
}

std::string SystemBusBase::nativeTextToUnicode(const std::string &native)
{
    if (busCharset() == CHARSET::UTF8)
        return native;
    return Transcoder(busCharset(), CHARSET::UTF8).transcode(native);
}

std::string SystemBusBase::unicodeTextToNative(const std::string &unicode)
{
    if (busCharset() == CHARSET::UTF8)
        return unicode;
    return Transcoder(CHARSET::UTF8, busCharset()).transcode(unicode);
}
