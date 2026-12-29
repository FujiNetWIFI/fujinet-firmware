#ifdef BUILD_ATARI // temporary

#include "diskTypeAtx.h"

#include <memory.h>
#include <optional>
#include <span>
#include <string.h>
#ifdef ESP_PLATFORM
  #include <esp_timer.h>
  #include <esp_idf_version.h>
  #if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 0, 0)
  #include <esp_random.h>
  #endif
#else
  #include <cstdlib>
  #include <ctime>
#endif


#include "../../include/debug.h"

#include "disk.h"
#include "disk/ATXMedia.h"

#include "fnSystem.h"

#include "utils.h"


#define ATX_MAGIC_HEADER 0x41543858 // "AT8X"
#define HEAD_TOLERANCE 2

/*
  Assuming 288RPM:
  4.8 revolutions per second
  0.208333... seconds per revolution

  The ATX format stores an angular position of 1-26042
  0.20833... / 26042 = 0.0000079998976013... = 8 microseconds per angular position

*/
/*
 Frequency with which to update the angular position counter.
 Counter is updated every
 US_ANGULAR_UNIT_TIME * ANGULAR_POSITION_UPDATE_FREQ microseconds.
 ANGULAR_POSITION_UPDATE_FREQ must be at least '8' (updates every
 8*8 = 64 microseconds) because the ESP timer fucntion won't allow
 frequencies lower than every 50 microseconds.
 "29" evenly divides 26042
*/
#define ANGULAR_POSITION_UPDATE_FREQ 29
#define ANGULAR_POSITION_INVALID 65535

// Most of the following timing constants come from S-Drive Max sources atx.c
// (converted from milliseconds to microseconds)

// Number of angular units in a full disk rotation
#define ANGULAR_UNIT_TOTAL 26042
// Number of microseconds for each angular unit
#define US_ANGULAR_UNIT_TIME 8
// Number of microseconds drive takes to process a request
#define US_DRIVE_REQUEST_DELAY_810 3220
#define US_DRIVE_REQUEST_DELAY_1050 3220
// Number of microseconds to calculate CRC
#define US_CRC_CALCULATION_810 2000
#define US_CRC_CALCULATION_1050 2000
// Number of microseconds drive takes to step 1 track
#define US_TRACK_STEP_810 5300
#define US_TRACK_STEP_1050 12410
// Number of microseconds drive head takes to settle after track stepping
#define US_HEAD_SETTLE_810 0
#define US_HEAD_SETTLE_1050 40000

#define MAX_RETRIES_1050 1
#define MAX_RETRIES_810 4

// Rounds to the nearest unit, so a position from an ATX comes out exactly as the image
// has it.
static uint16_t drivePosition(uint16_t turnPosition)
{
    return (turnPosition * ANGULAR_UNIT_TOTAL + TRACK_POSITIONS_PER_TURN / 2)
        / TRACK_POSITIONS_PER_TURN;
}

MediaTypeATX::~MediaTypeATX()
{
#ifdef ESP_PLATFORM
    // Destory any timer we may have
    if (_atx_timer != nullptr)
    {
        esp_timer_stop(_atx_timer);
        esp_timer_delete(_atx_timer);
    }
#endif
}

MediaTypeATX::MediaTypeATX()
{
    // Disallow HSIO
    _allow_hsio = false;

#ifdef ESP_PLATFORM
    // Create a timer to track our fake disk rotating
    esp_timer_create_args_t tcfg;
    tcfg.arg = this;
    tcfg.callback = on_timer;
    tcfg.dispatch_method = esp_timer_dispatch_t::ESP_TIMER_TASK;
    tcfg.name = nullptr;
    if (esp_timer_create(&tcfg, &_atx_timer) == ESP_OK)
        ESP_ERROR_CHECK(esp_timer_start_periodic(_atx_timer,
            US_ANGULAR_UNIT_TIME * ANGULAR_POSITION_UPDATE_FREQ));
    else
    {
        // Don't abort the whole device over a disk mount; rotation timing degrades.
        _atx_timer = nullptr;
        Debug_printv("could not create ATX rotation timer");
    }
#else
    srand((unsigned)time(0));
    __atx_position_time = fnSystem.micros();
#endif
}

/*
    Some notes on esp_timer_get_time() from:
    https://github.com/espressif/arduino-esp32/pull/1424
    * returns monotonic time in microseconds
    * can be called from tasks and interrupts
    * does not use any critical sections/mutexes
    * is thread safe
    * takes less than 1 microsecond to execute
*/
#ifdef ESP_PLATFORM
void MediaTypeATX::on_timer(void *info)
{
    MediaTypeATX *pAtx = (MediaTypeATX *)info;

    portENTER_CRITICAL(&pAtx->__atx_timerMux);

    pAtx->__atx_position_time = esp_timer_get_time();
    pAtx->__atx_current_angular_pos += ANGULAR_POSITION_UPDATE_FREQ;

    if (pAtx->__atx_current_angular_pos >= ANGULAR_UNIT_TOTAL)
    {
        pAtx->__atx_current_angular_pos -= ANGULAR_UNIT_TOTAL;
        pAtx->_atx_total_rotations++;
    }

    portEXIT_CRITICAL(&pAtx->__atx_timerMux);
}
#endif

#ifdef ESP_PLATFORM
uint16_t MediaTypeATX::_get_head_position()
{
    uint64_t us_now = esp_timer_get_time();

    portENTER_CRITICAL(&__atx_timerMux);
    uint64_t us_then = __atx_position_time;
    uint16_t pos = __atx_current_angular_pos;
    portEXIT_CRITICAL(&__atx_timerMux);

    /*
     Adjust the recorded angular position by the number of microseconds passed since
     it was recorded.
    */
    uint64_t us_diff;

    // Handle the rare case of a timer roll-over
    if (us_now > us_then)
    {
        us_diff = us_now - us_then;
    }
    else
    {
        us_diff = UINT64_MAX - us_now + us_then;
    }

    pos += us_diff / US_ANGULAR_UNIT_TIME;
    if (pos >= ANGULAR_UNIT_TOTAL)
        pos -= ANGULAR_UNIT_TOTAL;

    return pos;
}
#else
uint16_t MediaTypeATX::_get_head_position()
{
    uint64_t us_now = fnSystem.micros();
    uint64_t us_diff = us_now - __atx_position_time;
    uint64_t unit = us_diff / US_ANGULAR_UNIT_TIME;
    uint16_t pos = unit % ANGULAR_UNIT_TOTAL;
    _atx_total_rotations = unit / ANGULAR_UNIT_TOTAL;
    return pos;
}
#endif

// The head can move past a position between two checks, so this times the turn instead of
// watching for the head to come back.
void MediaTypeATX::_wait_full_rotation()
{
    uint32_t start = fnSystem.micros();
    while (static_cast<uint32_t>(fnSystem.micros()) - start
           < ANGULAR_UNIT_TOTAL * US_ANGULAR_UNIT_TIME)
    {
        NOP();
    }
}

void MediaTypeATX::_wait_head_position(uint16_t pos, uint16_t extra_delay)
{
    pos += extra_delay;
    if (pos >= ANGULAR_UNIT_TOTAL)
        pos -= ANGULAR_UNIT_TOTAL;

    uint16_t current = _get_head_position();

    if (current == pos)
    {
        return;
    }

    while (abs(_get_head_position() - pos) > HEAD_TOLERANCE)
    {
        NOP();
    }
}

void MediaTypeATX::_process_sector(uint8_t tracknum, size_t index, uint16_t sectorsize)
{
    const RecordedSector &sector = _backingMedia->trackSectors(tracknum, 0)[index];

    // Pause for the read head to be in the position of the sector
    _wait_head_position(drivePosition(sector.position),
                        ANGULAR_UNIT_TOTAL / _atx_sectors_per_track);

    // Copy data from the sector into the buffer if any is available
    if (!sector.status.noData)
    {
        ByteBuffer recorded;
        if (_backingMedia->readRecorded(tracknum, 0, index, recorded).is_error()
            || recorded.size() < sectorsize)
        {
            Debug_print("## The image doesn't hold all of this copy of the sector\r\n");
            _disk_controller_status |= DISK_CTRL_STATUS_SECTOR_MISSING;
        }
        else
        {
            memcpy(_disk_sectorbuff, recorded.data(), sectorsize);

            // Replace bytes with random data if part of this sector is weak
            if (sector.weakOffset.has_value())
            {
                Debug_printf("## Weak sector data starting at offset %u\r\n",
                             *sector.weakOffset);
#ifdef ESP_PLATFORM
                uint32_t rnd = esp_random();
#else
                uint32_t rnd = rand();
#endif
                // Fill the buffer from the offset to the end with our random 32 bit value
                for (int offset = *sector.weakOffset; offset < sectorsize;
                     offset += sizeof(rnd))
                    memcpy(_disk_sectorbuff + offset, &rnd, sizeof(rnd));
            }
        }
    }
    else
    {
        _disk_controller_status |= DISK_CTRL_STATUS_SECTOR_MISSING;
        Debug_printf("## Skipped data copy, setting DISK_CTRL_STATUS_SECTOR_MISSING\r\n");
    }

    if (sector.status.deleted)
    {
        _disk_controller_status |= DISK_CTRL_STATUS_SECTOR_DELETED;
        Debug_print("## Setting DISK_CTRL_STATUS_SECTOR_DELETED\r\n");
    }
    if (sector.status.dataCRCError || sector.status.addressCRCError)
    {
        _disk_controller_status |= DISK_CTRL_STATUS_CRC_ERROR;
        Debug_print("## Setting DISK_CTRL_STATUS_CRC_ERROR\r\n");
    }
    if (sector.status.lostData)
    {
        _disk_controller_status |= DISK_CTRL_STATUS_DATA_LOST;
        Debug_print("## Setting DISK_CTRL_STATUS_DATA_LOST\r\n");
        /* Notes from S-Drive Max source atx.c:
            On an Atari 810, we have to do some specific behavior when a long sector is encountered
            (the lost data bit is set):
            1. ATX images don't normally set the DRQ status bit because the behavior is different on
                810 vs. 1050 drives. In the case of the 810, the DRQ bit should be set.
            2. The 810 is "blind" to CRC errors on long sectors because it interrupts the FDC long
                before performing the CRC check.
        */
        if (_atx_drive_model == ATX_DRIVE_MODEL_810)
            _disk_controller_status |= DISK_CTRL_STATUS_DATA_PENDING;
    }
}

// Copies data for given track sector into disk buffer and sets status bits as appropriate
// Returns TRUE on error reading sector
error_is_true MediaTypeATX::_copy_track_sector_data(uint8_t tracknum, uint8_t sectornum, uint16_t sectorsize)
{
    Debug_printf("copy data track %d, sector %d\r\n", tracknum, sectornum);

    // Real drives don't clear out their buffer and some loaders care about this
    // because they check the checksum value, so we won't do it either...
    // memset(_disk_sectorbuff, 0, sectorsize);

    std::span<const RecordedSector> sectors = _backingMedia->trackSectors(tracknum, 0);

    _disk_controller_status = DISK_CTRL_STATUS_CLEAR;

    int retries = _atx_drive_model == ATX_DRIVE_MODEL_810 ? MAX_RETRIES_810 : MAX_RETRIES_1050;
    while (retries > 0)
    {
        retries--;

        // Iterate through every sector stored for this track and find the one closest to the current drive head position
        uint16_t current_pos = _get_head_position();
        std::optional<size_t> nearest;
        for (size_t idx = 0; idx < sectors.size(); idx++)
        {
            if (sectors[idx].address.sector == sectornum)
            {
                if (!nearest.has_value())
                {
                    nearest = idx;
                }
                else
                // Compare the distance from the head to this sector and the head to the previous matching sector
                {
                    int diff_this = drivePosition(sectors[idx].position) - current_pos;
                    int diff_last = drivePosition(sectors[*nearest].position) - current_pos;

                    // Conditions under which to replace the last matching sector:
                    if (
                        (diff_this == 0) ||                                          // We're currently over the right sector
                        (diff_this > 0 && diff_last < 0) ||                          // This sector is ahead of the current pos and the last was behind
                        (diff_this > 0 && diff_last > 0 && diff_this < diff_last) || // Both are ahead but this one is closer
                        (diff_this < 0 && diff_last < 0 && diff_this < diff_last)    // Both are behind but this one is closer
                    )
                    {
                        nearest = idx;
                    }
                }
            }
        }

        if (nearest.has_value())
        {
            _process_sector(tracknum, *nearest, sectorsize);
            // Skip any retires if our status is clear
            if (_disk_controller_status == DISK_CTRL_STATUS_CLEAR)
                retries = 0;
        }
        else
        {
            Debug_print("## Did not find sector with matching number\r\n");
            _disk_controller_status |= DISK_CTRL_STATUS_SECTOR_MISSING;
        }

        // Wait a full disk rotation before trying again
        if (retries != 0)
            _wait_full_rotation();
    }

    // Delay for the CRC calculation
    fnSystem.delay_microseconds(_atx_drive_model == ATX_DRIVE_MODEL_810 ? US_CRC_CALCULATION_810 : US_CRC_CALCULATION_1050);

    // Return error condition if our controller status isn't clear
    RETURN_ERROR_IF(_disk_controller_status != DISK_CTRL_STATUS_CLEAR);
}

// Returns TRUE if an error condition occurred
error_is_true MediaTypeATX::read(uint16_t sectornum, uint16_t *readcount)
{
#ifdef ESP_PLATFORM
    Debug_printf("ATX READ (%d) rots=%lu\r\n", sectornum, _atx_total_rotations);
#else
    unsigned int pos = _get_head_position();
    Debug_printf("ATX READ (%d) rots=%lu pos=%u\r\n", sectornum, _atx_total_rotations, pos);
#endif

    *readcount = 0;

    uint16_t sectorSize = sector_size(sectornum);

    // Calculate the track/sector we're accessing
    int tracknumber = (sectornum - 1) / _atx_sectors_per_track;
    int tracksector = (sectornum - 1) % _atx_sectors_per_track + 1; // sector numbers are 1-based

    if (tracknumber >= _backingMedia->cylinderCount())
    {
        Debug_printf("calculated track number %d > track count %d\r\n", tracknumber,
                     _backingMedia->cylinderCount());
        RETURN_ERROR_AS_TRUE();
    }
    int trackdiff = tracknumber < _atx_last_track ? _atx_last_track - tracknumber : tracknumber - _atx_last_track;
    _atx_last_track = tracknumber;

    // If needed, add a delay for moving to our fake track
    if (trackdiff > 0)
    {
        uint32_t us_delay = _atx_drive_model == ATX_DRIVE_MODEL_810 ? US_TRACK_STEP_810 * trackdiff + US_HEAD_SETTLE_810 : US_TRACK_STEP_1050 * trackdiff + US_HEAD_SETTLE_1050;
        fnSystem.delay_microseconds(us_delay);
    }

    // Add a fake drive CPU request handling delay
    fnSystem.delay_microseconds(
        _atx_drive_model == ATX_DRIVE_MODEL_810 ? US_DRIVE_REQUEST_DELAY_810 : US_DRIVE_REQUEST_DELAY_1050);

    *readcount = sectorSize;

    return _copy_track_sector_data((uint8_t)tracknumber, (uint8_t)tracksector, sectorSize);
}

void MediaTypeATX::status(uint8_t statusbuff[4])
{
    statusbuff[0] = DISK_DRIVE_STATUS_CLEAR;

    // Set the "drive running" bit only if we're emulating an 810
    if(_atx_drive_model == ATX_DRIVE_MODEL_810)
        statusbuff[0] |= DISK_DRIVE_STATUS_MOTOR_RUNNING;

    if (_disk_sector_size == DISK_BYTES_PER_SECTOR_DOUBLE)
        statusbuff[0] |= DISK_DRIVE_STATUS_DOUBLE_DENSITY;

    if (_atx_sectors_per_track == 26)
        statusbuff[0] |= DISK_DRIVE_STATUS_ENHANCED_DENSITY;

    statusbuff[1] = ~_disk_controller_status; // Negate the controller status

    // Set format timeout to the expected for XF551 only if this is a double-density disk
    statusbuff[2] = _disk_sector_size == DISK_BYTES_PER_SECTOR_DOUBLE
        ? ATX_FORMAT_TIMEOUT_XF551 : ATX_FORMAT_TIMEOUT_810_1050;
}

bool MediaTypeATX::hasHeader(fnFile *file)
{
    u32be_t magic;
    return fnio::fseek(file, 0, SEEK_SET) == 0
        && fnio::fread(&magic, 1, sizeof(magic), file) == sizeof(magic)
        && magic == ATX_MAGIC_HEADER;
}

mediatype_t MediaTypeATX::mount(fnFile *f, const char *filename, uint32_t /*disksize*/,
                                disk_access_flags_t /*access*/, fujiHost * /*host*/)
{
    Debug_print("ATX MOUNT\r\n");

    _disktype = MEDIATYPE_UNKNOWN;
    _backingMedia = Media::open<ATXMedia>(filename, f);
    if (_backingMedia == nullptr)
        return _disktype;

    TrackGeometry geometry = _backingMedia->trackGeometry(0, 0);
    _atx_sectors_per_track = geometry.sectorCount;
    _disk_sector_size = geometry.sectorSize;

    // Set the drive type to 810 if it's a single density disk, otherwise set it to 1050
    _atx_drive_model = geometry.encoding == TrackEncoding::FM
        ? ATX_DRIVE_MODEL_810 : ATX_DRIVE_MODEL_1050;

    _disk_num_sectors = _backingMedia->sectorCount();
    derive_percom_block(_disk_num_sectors);
    _disk_readonly = _backingMedia->isReadOnly();

#ifdef ESP_PLATFORM
    Debug_printv("Heap free: %lu",esp_get_free_internal_heap_size());
#endif

    return _disktype = MEDIATYPE_ATX;
}

void MediaTypeATX::unmount()
{
    _backingMedia.reset();
}

#endif /* BUILD_ATARI */
