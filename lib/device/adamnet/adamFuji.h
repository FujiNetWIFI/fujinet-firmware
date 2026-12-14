#ifndef ADAMFUJI_H
#define ADAMFUJI_H

#include "fujiDevice.h"

#include <cstdint>

#include "adamNetwork.h"
#include "disk.h"

#include "fujiHost.h"
#include "FujiMediaConfig.h"

#include "pinmap.h"

class adamFuji : public fujiDevice
{
#ifdef FN_ADAM_SD_CONFIG_PATH
    void mount_config_boot();
#endif
protected:
    size_t set_additional_direntry_details(fsdir_entry_t *f, uint8_t *dest,
                                           uint8_t maxlen) override;
    mediatype_t directoryMediaType(const char *filename) override {
        return JoinedMediaFormats<adamDisk::Formats>::entryType(filename);
    }

    void adamnet_enable_device(const FujiAdamPacket &packet);          // 0xD5
    void adamnet_disable_device(const FujiAdamPacket &packet);         // 0xD4
    void adamnet_get_time();               // 0xD2
    void adamnet_device_enable_status(const FujiAdamPacket &packet);   // 0xD1

    void adamnet_test_command();

    void adamnet_control_send(const FujiAdamPacket &packet) override;

    AdamNetStatus deviceStatus() override;
    bool reportsCommandFailed() override { return true; }

    void fujidev_set_device_fullpath(const FUJI_COMMAND_PACKET &packet) override;

    void shutdown() override;

public:
    bool status_wait_enabled = true;

    adamDisk *bootDisk = nullptr; // special disk drive just for configuration

    adamNetwork *network();

    void debug_tape();

    void setup() override;

#ifdef FN_BUTTON_C_BOOT_CONFIG
    void reboot_to_config();
#endif

    adamFuji();

    // ============ Wrapped Fuji commands ============
    void fujicmd_read_directory_entry(size_t maxlen, uint8_t addtl) override;
};

#endif // ADAMFUJI_H
