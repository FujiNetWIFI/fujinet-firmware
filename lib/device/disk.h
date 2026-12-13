#ifndef DEVICE_DISK_H
#define DEVICE_DISK_H

#ifdef BUILD_ATARI
#include "sio/disk.h"
#endif

#ifdef BUILD_RS232
#include "rs232/disk.h"
#endif

#ifdef BUILD_APPLE
#include "iwm/disk.h"
#endif

#ifdef BUILD_MAC
#include "mac/MacHD20.h"
#include "mac/floppy.h"
#endif

#ifdef BUILD_IEC
#include "iec/drive.h"
#endif

#ifdef BUILD_ADAM
#include "adamnet/disk.h"
#endif

#ifdef BUILD_LYNX
#include "comlynx/disk.h"
#endif

#ifdef BUILD_S100
#include "s100spi/disk.h"
#endif

#ifdef NEW_TARGET
#include "new/disk.h"
#endif

#ifdef BUILD_CX16
#include "cx16_i2c/disk.h"
#endif

#ifdef BUILD_RC2014
#include "rc2014/disk.h"
#endif

#ifdef BUILD_COCO
#include "drivewire/disk.h"
#endif

#endif // DEVICE_DISK_H
