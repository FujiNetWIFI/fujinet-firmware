#ifdef BUILD_ATARI

#include "disk.h"

#include <cstdlib>
#include <cstring>
#include <memory.h>

#include "../../include/debug.h"

#include "sioFuji.h"
#include "disk/TrackMedia.h"
#include "fnSystem.h"
#include "utils.h"

constexpr int HEAD_TOLERANCE = 2;

// Most of the timing constants come from the S-Drive Max sources, atx.c,
// converted from milliseconds to microseconds.
// The drive counts a turn in 8 microsecond units: 26042 of them at 288 RPM.
constexpr uint32_t ANGULAR_UNIT_TOTAL = 26042;
constexpr uint32_t US_ANGULAR_UNIT_TIME = 8;
constexpr uint32_t US_DRIVE_REQUEST_DELAY_810 = 3220;
constexpr uint32_t US_DRIVE_REQUEST_DELAY_1050 = 3220;
constexpr uint32_t US_CRC_CALCULATION_810 = 2000;
constexpr uint32_t US_CRC_CALCULATION_1050 = 2000;
constexpr uint32_t US_TRACK_STEP_810 = 5300;
constexpr uint32_t US_TRACK_STEP_1050 = 12410;
constexpr uint32_t US_HEAD_SETTLE_810 = 0;
constexpr uint32_t US_HEAD_SETTLE_1050 = 40000;

constexpr int MAX_TRIES_810 = 4;

sioDisk::sioDisk()
{
    device_active = false;
}

TrackMedia &sioDisk::atxMedia() const
{
    return static_cast<MediaTypeATX &>(*_media).trackMedia();
}

void sioDisk::resetDrive()
{
    _controllerStatus = DISK_CTRL_STATUS_CLEAR;
    _cylinder = 0;
    _startTime = fnSystem.micros();
}

bool sioDisk::is810() const
{
    return atxMedia().trackGeometry(0, 0).encoding == TrackEncoding::FM;
}

// The computer numbers sectors from one, up one side of a cylinder and then the other.
CHS sioDisk::locate(uint16_t sectorNum) const
{
    uint8_t sectorsPerTrack = atxMedia().trackGeometry(0, 0).sectorCount;
    uint16_t track = (sectorNum - 1) / sectorsPerTrack;
    return {static_cast<uint16_t>(track / atxMedia().sideCount()),
            static_cast<uint8_t>(track % atxMedia().sideCount()),
            static_cast<uint8_t>((sectorNum - 1) % sectorsPerTrack)};
}

uint16_t sioDisk::headPosition() const
{
    return (fnSystem.micros() - _startTime) / US_ANGULAR_UNIT_TIME % ANGULAR_UNIT_TOTAL;
}

// The head can move past a position between two checks, so this times the turn instead of
// watching for the head to come back.
void sioDisk::waitFullRotation()
{
    uint64_t start = fnSystem.micros();
    while (fnSystem.micros() - start < ANGULAR_UNIT_TOTAL * US_ANGULAR_UNIT_TIME)
    {
        NOP();
    }
}

void sioDisk::waitHeadPosition(uint16_t pos)
{
    if (headPosition() == pos)
        return;

    while (abs(headPosition() - pos) > HEAD_TOLERANCE)
    {
        NOP();
    }
}

void sioDisk::moveHead(uint16_t cylinder)
{
    int steps = abs(cylinder - _cylinder);
    _cylinder = cylinder;
    if (steps > 0)
        fnSystem.delay_microseconds(
            is810() ? US_TRACK_STEP_810 * steps + US_HEAD_SETTLE_810
                    : US_TRACK_STEP_1050 * steps + US_HEAD_SETTLE_1050);
}

// Rounds to the nearest unit, so a position from an ATX comes out exactly as the image
// has it.
static uint16_t drivePosition(uint16_t turnPosition)
{
    return (turnPosition * ANGULAR_UNIT_TOTAL + TRACK_POSITIONS_PER_TURN / 2)
        / TRACK_POSITIONS_PER_TURN;
}

// A copy-protected track can have several sectors with the same number. This picks the
// one that passes under the head next.
std::optional<size_t> sioDisk::nearestCopy(const CHS &place) const
{
    uint16_t currentPos = headPosition();
    std::span<const RecordedSector> sectors =
        atxMedia().trackSectors(place.cylinder, place.side);
    std::optional<size_t> nearest;
    for (size_t idx = 0; idx < sectors.size(); idx++)
    {
        // Sectors are numbered from one on the disk.
        if (sectors[idx].address.sector != place.sector + 1)
            continue;
        if (!nearest.has_value())
        {
            nearest = idx;
            continue;
        }

        int diffThis = drivePosition(sectors[idx].position) - currentPos;
        int diffLast = drivePosition(sectors[*nearest].position) - currentPos;
        if (diffThis == 0                                            // under the head now
            || (diffThis > 0 && diffLast < 0)                        // ahead, last behind
            || (diffThis > 0 && diffLast > 0 && diffThis < diffLast) // both ahead, closer
            || (diffThis < 0 && diffLast < 0 && diffThis < diffLast)) // both behind, closer
            nearest = idx;
    }
    return nearest;
}

void sioDisk::readCopy(const CHS &place, size_t index, uint16_t size)
{
    // A copy, because reading the data can replace the list.
    RecordedSector sector = atxMedia().trackSectors(place.cylinder, place.side)[index];

    // Wait for the whole sector to pass under the head.
    uint16_t sectorAngle = ANGULAR_UNIT_TOTAL / atxMedia().trackGeometry(0, 0).sectorCount;
    waitHeadPosition((drivePosition(sector.position) + sectorAngle) % ANGULAR_UNIT_TOTAL);

    ByteBuffer recorded;
    if (sector.status.noData)
    {
        _controllerStatus |= DISK_CTRL_STATUS_SECTOR_MISSING;
        Debug_print("## Skipped data copy, setting DISK_CTRL_STATUS_SECTOR_MISSING\r\n");
    }
    else if (atxMedia().readRecorded(place.cylinder, place.side, index, recorded).is_error()
             || recorded.size() < size)
    {
        Debug_print("## The image doesn't hold all of this copy of the sector\r\n");
        _controllerStatus |= DISK_CTRL_STATUS_SECTOR_MISSING;
    }
    else
    {
        memcpy(_media->_disk_sectorbuff, recorded.data(), size);

        if (sector.weakOffset.has_value())
        {
            Debug_printf("## Weak sector data starting at offset %u\r\n", *sector.weakOffset);
            uint32_t rnd = fnSystem.random();
            for (int offset = *sector.weakOffset; offset < size; offset += sizeof(rnd))
                memcpy(_media->_disk_sectorbuff + offset, &rnd, sizeof(rnd));
        }
    }

    if (sector.status.deleted)
        _controllerStatus |= DISK_CTRL_STATUS_SECTOR_DELETED;
    if (sector.status.dataCRCError || sector.status.addressCRCError)
        _controllerStatus |= DISK_CTRL_STATUS_CRC_ERROR;
    if (sector.status.lostData)
    {
        _controllerStatus |= DISK_CTRL_STATUS_DATA_LOST;
        /* Notes from S-Drive Max source atx.c:
            On an Atari 810, we have to do some specific behavior when a long sector is
            encountered (the lost data bit is set):
            1. ATX images don't normally set the DRQ status bit because the behavior is
                different on 810 vs. 1050 drives. In the case of the 810, the DRQ bit should
                be set.
            2. The 810 is "blind" to CRC errors on long sectors because it interrupts the FDC
                long before performing the CRC check.
        */
        if (is810())
            _controllerStatus |= DISK_CTRL_STATUS_DATA_PENDING;
    }
}

// Leaves the sector in _disk_sectorbuff. A real drive never clears its buffer, and some
// loaders checksum what's left in it after a failed read.
error_is_true sioDisk::readSector(uint16_t sectorNum)
{
    CHS place = locate(sectorNum);
    uint16_t size = _media->sector_size(sectorNum);
    Debug_printf("disk READ sector %d: cylinder %d, side %d, pos=%u\r\n", sectorNum,
                 place.cylinder, place.side, headPosition());

    moveHead(place.cylinder);
    fnSystem.delay_microseconds(is810() ? US_DRIVE_REQUEST_DELAY_810
                                        : US_DRIVE_REQUEST_DELAY_1050);

    _controllerStatus = DISK_CTRL_STATUS_CLEAR;
    int tries = is810() ? MAX_TRIES_810 : 1;
    while (tries > 0)
    {
        tries--;

        std::optional<size_t> index = nearestCopy(place);
        if (index.has_value())
        {
            readCopy(place, *index, size);
            if (_controllerStatus == DISK_CTRL_STATUS_CLEAR)
                break;
        }
        else
        {
            Debug_print("## Did not find sector with matching number\r\n");
            _controllerStatus |= DISK_CTRL_STATUS_SECTOR_MISSING;
        }

        if (tries > 0)
            waitFullRotation();
    }

    fnSystem.delay_microseconds(is810() ? US_CRC_CALCULATION_810 : US_CRC_CALCULATION_1050);

    RETURN_ERROR_IF(_controllerStatus != DISK_CTRL_STATUS_CLEAR);
}

// Read disk data and send to computer
void sioDisk::sio_read(const FujiSIOPacket &packet)
{
    if (packet.command() == CMD::DISK_HSIO_READ && !_media->_allow_hsio)
        return;

    uint16_t sectorNum = packet.param(0);
    if (!sectorNum || sectorNum > _media->_disk_num_sectors)
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);

    // Debug_print("disk READ\n");

    if (_media == nullptr)
    {
        // Send error but dummy sector.
        uint8_t dummySector[128];
        memset(dummySector,0,sizeof(dummySector));
        SYSTEM_BUS.transaction_send(dummySector,128,true);
        return;
    }

    if (isATX())
    {
        error_is_true result = readSector(sectorNum);
        SYSTEM_BUS.transaction_send(_media->_disk_sectorbuff, _media->sector_size(sectorNum),
                                    result.is_error());
        return;
    }

    uint16_t readcount;

    bool err = _media->read(sectorNum, &readcount).is_error();

    // Send result to Atari
    SYSTEM_BUS.transaction_send(_media->_disk_sectorbuff, readcount, err);
}

// Write disk data from computer
void sioDisk::sio_write(const FujiSIOPacket &packet)
{
    if ((packet.command() == CMD::DISK_HSIO_PUT || packet.command() == CMD::DISK_HSIO_WRITE)
        && !_media->_allow_hsio)
        return;

    uint16_t sectorNum = packet.param(0);
    bool verify = true;
    if (packet.command() == CMD::DISK_PUT || packet.command() == CMD::DISK_HSIO_PUT)
        verify = false;

    SYSTEM_BUS.transaction_accept(TRANS_STATE::WILL_GET);

    // Debug_print("disk WRITE\n");

    if (_media != nullptr)
    {
        uint16_t sectorSize = _media->sector_size(sectorNum);

        if (SYSTEM_BUS.transaction_get(_media->_disk_sectorbuff, sectorSize).is_success()
            && _media->write(sectorNum, verify).is_success())
        {
            SYSTEM_BUS.transaction_success();
            return;
        }
    }

    SYSTEM_BUS.transaction_error();
}

// Status
void sioDisk::sio_status(const FujiSIOPacket &packet)
{
    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);

    Debug_print("disk STATUS\n");

    /* STATUS BYTES
        #0 - Drive status
            Bit 7 = 1: 26 sectors per track (1050/XF551 drive)
            Bit 6 = 1: Double sided disk (XF551 drive)
            Bit 5 = 1: Double density (XF551 drive)
            Bit 4 = 1: Motor running (always 0 on XF551)

            Bit 3 = 1: Failed due to write protected disk
            Bit 2 = 1: Unsuccessful PUT operation
            Bit 1 = 1: Receive error on last data frame (XF551)
            Bit 0 = 1: Receive error on last command frame (XF551)

        #1 - Floppy drive controller status (inverted from FDC)
            Bit 7 = 0: Drive not ready (1050 drive)
            Bit 6 = 0: Write protect error
            Bit 5 = 0: Deleted sector (sector marked as deleted in sector header)
            Bit 4 = 0: Record not found (missing sector)

            Bit 3 = 0: CRC error
            Bit 2 = 0: Lost data
            Bit 1 = 0: Data request pending
            Bit 0 = 0: Busy

        #2 - Format timeout
              810 drive: $E0 = 224 vertical blanks (4 mins NTSC)
            XF551 drive: $FE = 254 veritcal blanks (4.5 mins NTSC)

        #3 - Unused ($00)
    */
    // TODO: Why $DF for second byte?
#define DRIVE_DEFAULT_TIMEOUT_810 0xE0
#define DRIVE_DEFAULT_TIMEOUT_XF551 0xFE

    uint8_t _status[4];
    _status[0] = 0x00;

    if (_media != nullptr)
    {
        if (_media->_disk_num_sectors == 1040)
        {
            _status[0] |= 0x80; // 1050 density
        }

        if (_media->_disk_sector_size == 256)
        {
            _status[0] |= 0x20; // Double density
        }

        if (_media->_disk_num_sectors == 1440 || _media->_disk_num_sectors == 2880)
        {
            _status[0] |= 0x40; // Double sided
        }
    }

    _status[1] = ~DISK_CTRL_STATUS_CLEAR; // Negation of default clear status
    _status[2] = DRIVE_DEFAULT_TIMEOUT_810;
    _status[3] = 0x00;

    if (_media != nullptr)
        _media->status(_status);

    if (isATX())
        _status[1] = ~_controllerStatus;

    if (_media != nullptr && _media->isReadOnly())
    {
        _status[0] |= DISK_DRIVE_STATUS_WRITE_PROTECT_ERROR;
        _status[1] &= ~DISK_CTRL_STATUS_WRITE_PROTECT_ERROR;
    }

    Debug_printf("response: 0x%02x, 0x%02x, 0x%02x\n", _status[0], _status[1], _status[2]);

    SYSTEM_BUS.transaction_send(_status, sizeof(_status), false);
}

// Disk format
void sioDisk::sio_format()
{
    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);

    Debug_print("disk FORMAT\n");

    if (_media == nullptr)
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

    uint16_t responsesize;
    bool err = _media->format(&responsesize).is_error();

    // Send to computer
    SYSTEM_BUS.transaction_send(_media->_disk_sectorbuff, responsesize, err);
}

// Read percom block
void sioDisk::sio_read_percom_block()
{
    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);

    Debug_print("disk READ PERCOM BLOCK\n");

    if (_media == nullptr)
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

#ifdef VERBOSE_DISK
    _media->dump_percom_block();
#endif
    SYSTEM_BUS.transaction_send((uint8_t *)&_media->_percomBlock, sizeof(_media->_percomBlock), false);
}

// Write percom block
void sioDisk::sio_write_percom_block()
{
    SYSTEM_BUS.transaction_accept(TRANS_STATE::WILL_GET);

    Debug_print("disk WRITE PERCOM BLOCK\n");

    if (_media == nullptr
        || SYSTEM_BUS.transaction_get(&_media->_percomBlock,
                                      sizeof(_media->_percomBlock)).is_error())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

#ifdef VERBOSE_DISK
    _media->dump_percom_block();
#endif
    SYSTEM_BUS.transaction_success();
}

// The extension picks out tapes and programs; a disk image's header says what it is.
error_is_true sioDisk::mount(fnFile *fileh, const char *filename, uint32_t disksize,
                             disk_access_flags_t access_mode, fujiHost *host)
{
    // TAPE or CASSETTE: use this function to send file info to cassette device
    //  MediaType::discover_mediatype(filename) can detect CAS and WAV files
    Debug_print("disk MOUNT\n");

    unmount();
    _media.reset();

    // Determine MediaType based on filename extension
    mediatype_t disk_type = MEDIATYPE_UNKNOWN;
    if (filename != nullptr)
        disk_type = MediaType::discover_mediatype(filename);

    // Now mount based on MediaType
    switch (disk_type)
    {
    case MEDIATYPE_CAS:
    case MEDIATYPE_WAV:
        // open the cassette file
        _is_tape = true;
        SYSTEM_BUS.platformFuji->cassette()->mount_cassette_file(fileh, disksize);
        RETURN_SUCCESS_AS_FALSE();
        // TODO left off here for tape cassette
        break;
    default:
        if (mount_disk_media(fileh, filename, disksize, disk_type, access_mode, host)
            == MEDIATYPE_UNKNOWN)
            RETURN_ERROR_AS_TRUE();
        RETURN_SUCCESS_AS_FALSE();
    }
}

// Mount a disk media type directly (ATR/XEX/ATX).
// Unlike mount(), this does NOT route CAS/WAV to the cassette handler,
// so it is safe to call from within cassette code (avoids recursive mount).
mediatype_t sioDisk::mount_disk_media(fnFile *f, const char *filename, uint32_t disksize,
                                       mediatype_t disk_type, disk_access_flags_t access_mode,
                                       fujiHost *host)
{
    Debug_print("disk MOUNT\n");

    // Destroy any existing MediaType
    _media.reset();

    if (MediaTypeATX::hasHeader(f))
        _media = std::make_unique<MediaTypeATX>();
    else if (disk_type == MEDIATYPE_XEX)
        _media = std::make_unique<MediaTypeXEX>();
    else
        _media = std::make_unique<MediaTypeATR>();
    device_active = true;
    mediatype_t mounted = _media->mount(f, filename, disksize, access_mode, host);
    if (mounted == MEDIATYPE_UNKNOWN)
    {
        _media.reset();
        device_active = false;
    }
    resetDrive();
    return mounted;
}

// Destructor
sioDisk::~sioDisk()
{
    _media.reset();
}

// Unmount disk file
void sioDisk::unmount()
{
    Debug_print("disk UNMOUNT\n");

    // A tape has no MediaType: the cassette holds its file
    if (_is_tape)
    {
        _is_tape = false;
        SYSTEM_BUS.platformFuji->cassette()->umount_cassette_file();
        SYSTEM_BUS.platformFuji->cassette()->sio_disable_cassette();
    }

    if (_media != nullptr)
    {
        _media->unmount();
        device_active = false;
        _media.reset();
    }
}

// Create blank disk
success_is_true sioDisk::write_blank(fnFile *f, const NewDiskRequest &req)
{
    Debug_print("disk CREATE NEW IMAGE\n");

    return MediaTypeATR::create(f, req.sectorSize, req.numSectors);
}

// Process command
void sioDisk::sio_process(const FujiSIOPacket &packet)
{
    if (_media == nullptr || _media->_disktype == MEDIATYPE_UNKNOWN)
        return;

    if ((device_active == false && packet.device() != FUJI_DEVICEID::DISK) || // not active and not D1
        (device_active == false && SYSTEM_BUS.theFuji->boot_config == false)) // not active and not config boot
        return;

    Debug_printf("disk sio_process(), baud: %d\n", SYSTEM_BUS.getBaudrate());

    switch (packet.command())
    {
    case CMD::DISK_READ:
    case CMD::DISK_HSIO_READ:
        sio_read(packet);
        break;
    case CMD::DISK_PUT:
    case CMD::DISK_HSIO_PUT:
    case CMD::DISK_WRITE:
    case CMD::DISK_HSIO_WRITE:
        sio_write(packet);
        break;
    case CMD::DISK_STATUS:
    case CMD::DISK_HSIO_STATUS:
        if (isConfigDevice == true)
        {
            if (SYSTEM_BUS.theFuji->boot_config == true)
            {
                if (status_wait_count > 0 && SYSTEM_BUS.platformFuji->status_wait_enabled)
                {
                    Debug_print("ignoring status command\n");
                    status_wait_count--;
                }
                else
                {
                    device_active = true;
                    sio_status(packet);
                }
            }
        }
        else
        {
            if (packet.command() == CMD::DISK_HSIO_STATUS && _media->_allow_hsio == false)
                break;
            sio_status(packet);
        }
        return;
    case CMD::DISK_FORMAT:
    case CMD::DISK_FORMAT_MEDIUM:
        sio_format();
        return;
    case CMD::DISK_HSIO_FORMAT:
    case CMD::DISK_HSIO_FORMAT_MEDIUM:
        if (_media->_allow_hsio)
        {
            sio_format();
            return;
        }
        break;
    case CMD::DISK_PERCOM_READ:
        sio_read_percom_block();
        return;
    case CMD::DISK_PERCOM_WRITE:
        sio_write_percom_block();
        return;
    case CMD::DISK_HSIO_INDEX:
        if (_media->_allow_hsio)
        {
            sio_high_speed();
            SYSTEM_BUS.toggleBaudrate();
            return;
        }
        break;
    default:
        SYSTEM_BUS.transaction_error();
        return;
    }
}

#endif /* BUILD_ATARI */
