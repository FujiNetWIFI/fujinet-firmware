#ifndef _MEDIATYPE_ATX_
#define _MEDIATYPE_ATX_

#ifdef ESP_PLATFORM
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

#include <memory>

#include "diskType.h"

#define ATX_DRIVE_MODEL_810 0
#define ATX_DRIVE_MODEL_1050 1

#define ATX_FORMAT_TIMEOUT_810_1050 0xE0
#define ATX_FORMAT_TIMEOUT_XF551 0xFE

// Not included: media.h includes this file, and ATXMedia.h includes media.h.
class ATXMedia;

// Reads an ATXMedia the way an 810 or 1050 reads a disk, because protected programs time it.
class MediaTypeATX : public MediaType
{
private:
    std::unique_ptr<ATXMedia> _backingMedia;

    uint8_t _atx_last_track = 0;
    uint8_t _atx_sectors_per_track = 18;

    uint8_t _atx_drive_model = ATX_DRIVE_MODEL_810;

#ifdef ESP_PLATFORM
    portMUX_TYPE __atx_timerMux = portMUX_INITIALIZER_UNLOCKED;
#endif

    uint64_t __atx_position_time;
    uint16_t __atx_current_angular_pos = 0;
    uint32_t _atx_total_rotations = 0;

#ifdef ESP_PLATFORM
    esp_timer_handle_t _atx_timer = nullptr;
#endif

    error_is_true _copy_track_sector_data(uint8_t tracknum, uint8_t sectornum, uint16_t sectorsize);
    void _process_sector(uint8_t tracknum, size_t index, uint16_t sectorsize);

    uint16_t _get_head_position();
    void _wait_full_rotation();
    void _wait_head_position(uint16_t pos, uint16_t extra_delay);

public:
    error_is_true read(uint16_t sectornum, uint16_t *readcount) override;

    mediatype_t mount(fnFile *f, const char *filename, uint32_t disksize,
                      disk_access_flags_t access, fujiHost *host) override;
    void unmount() override;

    void status(uint8_t statusbuff[4]) override;

    static bool hasHeader(fnFile *file);
    static void on_timer(void *info);

    MediaTypeATX();
    ~MediaTypeATX();
};


#endif // _MEDIATYPE_ATX_
