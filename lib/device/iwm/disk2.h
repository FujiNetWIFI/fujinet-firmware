#ifdef BUILD_APPLE
#ifndef DISK2_H
#define DISK2_H

#include <atomic>

#include "disk.h"
#include "../media/media.h"

class iwmDisk2 : public iwmDisk
{

protected:
    int track_pos;
    int old_pos;
    uint8_t oldphases;

    std::atomic<bool> _media_ready{false};
    std::atomic<int> _media_users{0};

    std::unique_ptr<MediaTypeWOZ> _wozMedia;

    void retire_media();
    void copy_track_from_media(int indicator);

public:
    iwmDisk2();
    void init();
    error_is_true mount(fnFile *fileh, const char *filename, uint32_t disksize,
                        disk_access_flags_t access_mode, fujiHost *host = nullptr) override;
    error_is_true write_blank(fnFile *f, uint16_t sectorSize, uint16_t numSectors);
    void unmount() override;
    bool isMounted() const override { return device_active && _wozMedia != nullptr; }
    int get_track_pos() { return track_pos; };
    bool phases_valid(uint8_t phases);
    success_is_true move_head();
    void change_track(int indicator);

    error_is_true writeNibbles(int quarterTrack, size_t trackBegin, const uint8_t *nibbles,
                               size_t count);

    ~iwmDisk2();
};

#endif
#endif /* BUILD_APPLE */
