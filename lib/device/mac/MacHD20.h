#ifdef BUILD_MAC
#ifndef MAC_HD20_H
#define MAC_HD20_H

#include "MacDiskDrive.h"

// An HD20 hard disk, which the Mac reaches through the DCD protocol
class MacHD20 : public MacDiskDrive
{
protected:
  MediaType *createMedia(mediatype_t type) override;
  void mediaMounted() override;
  void dcdStatus(uint8_t *buffer);

public:
  void unmount() override;

  // Called from the bus service loop: flush an idle write cache
  void flushIfIdle();

  void shutdown() override {}
  void process(mac_cmd_t cmd) override;
};

#endif // MAC_HD20_H
#endif // BUILD_MAC
