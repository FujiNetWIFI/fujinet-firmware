#ifndef LYNXFUJI_H
#define LYNXFUJI_H

#include "fujiDevice.h"

#include <cstdint>
#include <cassert>

#include "lynxNetwork.h"
#include "disk.h"
#include "netstream.h"

#include "fujiHost.h"
#include "FujiMediaConfig.h"
#include "fujiDevice.h"



class lynxFuji : public fujiDevice
{
private:
    lynxNetStream _streamDev;

protected:
    size_t set_additional_direntry_details(fsdir_entry_t *f, uint8_t *dest,
                                           uint8_t maxlen) override;
    // lynxDisk serves any file, so every entry lists as one it can mount.
    mediatype_t directoryMediaType(const char * /*filename*/) override {
        return MEDIATYPE_ROM;
    }

    void fujicmd_get_time();                             // 0xD2
    void fujicmd_new_disk() override;
    void fujicmd_enable_netstream(int port, size_t host_payload_len);

    void comlynx_process(const FujiLynxPacket &packet) override;

    void shutdown() override;

public:
    void setup() override;

    lynxFuji();
};

#endif // LYNXFUJI_H
