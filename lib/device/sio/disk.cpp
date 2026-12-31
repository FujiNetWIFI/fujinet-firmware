#ifdef BUILD_ATARI

#include "disk.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "../../include/debug.h"

#include "sioFuji.h"
#include "fnSystem.h"
#include "utils.h"

constexpr size_t SECTOR_BUFFER_SIZE = 512;
// Marks the end of the list of bad sectors a drive answers FORMAT with.
constexpr uint16_t BAD_SECTOR_LIST_END = 0xFFFF;

constexpr uint8_t FORMAT_TIMEOUT_810 = 0xE0;
constexpr uint8_t FORMAT_TIMEOUT_XF551 = 0xFE;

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

constexpr uint8_t CYLINDERS_8_INCH = 77;

sioDisk::sioDisk()
{
    device_active = false;
}

void sioDisk::resetDrive()
{
    _sectorBuffer.assign(SECTOR_BUFFER_SIZE, 0);
    _controllerStatus = DISK_CTRL_STATUS_CLEAR;
    _cylinder = 0;
    _startTime = fnSystem.micros();
}

bool sioDisk::is810() const
{
    return _media->trackGeometry(0, 0).encoding == TrackEncoding::FM;
}

uint16_t sioDisk::sectorSize() const
{
    return _media->trackGeometry(0, 0).sectorSize;
}

// The first three sectors are 128 bytes unless every sector is 512.
uint16_t sioDisk::sectorSize(uint16_t sectorNum) const
{
    uint16_t size = sectorSize();
    if (size == 512)
        return 512;
    return sectorNum <= 3 ? 128 : size;
}

// The computer numbers sectors from one, up one side of a cylinder and then the other.
CHS sioDisk::locate(uint16_t sectorNum) const
{
    uint8_t sectorsPerTrack = _media->trackGeometry(0, 0).sectorCount;
    uint16_t track = (sectorNum - 1) / sectorsPerTrack;
    return {static_cast<uint16_t>(track / _media->sideCount()),
            static_cast<uint8_t>(track % _media->sideCount()),
            static_cast<uint8_t>((sectorNum - 1) % sectorsPerTrack)};
}

PercomBlock sioDisk::describeDisk() const
{
    if (!_media->recordsLayout())
    {
        // A program short enough to fit is served as an ordinary double-density disk.
        if (_media->sectorCount() == 720 && sectorSize() == 256)
            return PercomBlock::singleSided(40, 18, PERCOM_DENSITY_MFM, 256);
        return PercomBlock::singleSided(1, _media->sectorCount(), PERCOM_DENSITY_FM,
                                        sectorSize());
    }

    PercomBlock block = PercomBlock::fromMedia(*_media);
    // An 8" disk has 26 sectors a track, but this is what the drive has always answered
    // for one (#2785).
    if (block.numTracks == CYLINDERS_8_INCH)
    {
        block.sectorsPerTrack = 18;
        if (block.density == PERCOM_DENSITY_FM)
            block.numSides = 0;
    }
    return block;
}

uint16_t sioDisk::headPosition() const
{
    return (fnSystem.micros() - _startTime) / US_ANGULAR_UNIT_TIME % ANGULAR_UNIT_TOTAL;
}

void sioDisk::driveDelay(uint32_t microseconds)
{
    if (realTime())
        fnSystem.delay_microseconds(microseconds);
}

// The head can move past a position between two checks, so this times the turn instead of
// watching for the head to come back.
void sioDisk::waitFullRotation()
{
    if (!realTime())
        return;

    uint64_t start = fnSystem.micros();
    while (fnSystem.micros() - start < ANGULAR_UNIT_TOTAL * US_ANGULAR_UNIT_TIME)
    {
        NOP();
    }
}

void sioDisk::waitHeadPosition(uint16_t pos)
{
    if (!realTime() || headPosition() == pos)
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
        driveDelay(is810() ? US_TRACK_STEP_810 * steps + US_HEAD_SETTLE_810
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
    std::span<const RecordedSector> sectors = _media->trackSectors(place.cylinder, place.side);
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
    RecordedSector sector = _media->trackSectors(place.cylinder, place.side)[index];

    // Wait for the whole sector to pass under the head.
    uint16_t sectorAngle = ANGULAR_UNIT_TOTAL / _media->trackGeometry(0, 0).sectorCount;
    waitHeadPosition((drivePosition(sector.position) + sectorAngle) % ANGULAR_UNIT_TOTAL);

    ByteBuffer recorded;
    if (sector.status.noData)
    {
        _controllerStatus |= DISK_CTRL_STATUS_SECTOR_MISSING;
        Debug_print("## Skipped data copy, setting DISK_CTRL_STATUS_SECTOR_MISSING\r\n");
    }
    else if (_media->readRecorded(place.cylinder, place.side, index, recorded).is_error()
             || recorded.size() < size)
    {
        Debug_print("## The image doesn't hold all of this copy of the sector\r\n");
        _controllerStatus |= DISK_CTRL_STATUS_SECTOR_MISSING;
    }
    else
    {
        memcpy(_sectorBuffer.data(), recorded.data(), size);

        if (sector.weakOffset.has_value())
        {
            Debug_printf("## Weak sector data starting at offset %u\r\n", *sector.weakOffset);
            uint32_t rnd = fnSystem.random();
            for (int offset = *sector.weakOffset; offset < size; offset += sizeof(rnd))
                memcpy(_sectorBuffer.data() + offset, &rnd, sizeof(rnd));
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

// Leaves the sector in _sectorBuffer. A real drive never clears its buffer, and some loaders
// checksum what's left in it after a failed read.
error_is_true sioDisk::readSector(uint16_t sectorNum)
{
    CHS place = locate(sectorNum);
    uint16_t size = sectorSize(sectorNum);
    Debug_printf("disk READ sector %d: cylinder %d, side %d, pos=%u\r\n", sectorNum,
                 place.cylinder, place.side, headPosition());

    moveHead(place.cylinder);
    driveDelay(is810() ? US_DRIVE_REQUEST_DELAY_810 : US_DRIVE_REQUEST_DELAY_1050);

    _controllerStatus = DISK_CTRL_STATUS_CLEAR;
    // Without recorded positions, every try would read the same thing.
    int tries = realTime() && is810() ? MAX_TRIES_810 : 1;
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

    driveDelay(is810() ? US_CRC_CALCULATION_810 : US_CRC_CALCULATION_1050);

    RETURN_ERROR_IF(_controllerStatus != DISK_CTRL_STATUS_CLEAR);
}

// Writes the data the computer sent, which is in _sectorBuffer.
error_is_true sioDisk::writeSector(uint16_t sectorNum)
{
    if (sectorNum == 0 || sectorNum > _media->sectorCount())
        RETURN_ERROR_AS_TRUE();

    CHS place = locate(sectorNum);
    std::optional<size_t> index = nearestCopy(place);
    if (!index.has_value())
        RETURN_ERROR_AS_TRUE();

    ByteBuffer data(_sectorBuffer.begin(), _sectorBuffer.begin() + sectorSize(sectorNum));
    if (_media->writeRecorded(place.cylinder, place.side, *index, data,
                              DataMark::NORMAL).is_error())
        RETURN_ERROR_AS_TRUE();

    _controllerStatus = DISK_CTRL_STATUS_CLEAR;
    RETURN_SUCCESS_AS_FALSE();
}

// Read disk data and send to computer
void sioDisk::sio_read(const FujiSIOPacket &packet)
{
    if (packet.command() == CMD::DISK_HSIO_READ && !allowsHighSpeed())
        return;

    uint16_t sectorNum = packet.param(0);
    if (!sectorNum || sectorNum > _media->sectorCount())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);

    error_is_true result = readSector(sectorNum);
    SYSTEM_BUS.transaction_send(_sectorBuffer.data(), sectorSize(sectorNum),
                                result.is_error());
}

// Write disk data from computer
void sioDisk::sio_write(const FujiSIOPacket &packet)
{
    if ((packet.command() == CMD::DISK_HSIO_PUT || packet.command() == CMD::DISK_HSIO_WRITE)
        && !allowsHighSpeed())
        return;

    uint16_t sectorNum = packet.param(0);
    SYSTEM_BUS.transaction_accept(TRANS_STATE::WILL_GET);

    if (SYSTEM_BUS.transaction_get(_sectorBuffer.data(), sectorSize(sectorNum)).is_success()
        && writeSector(sectorNum).is_success())
        SYSTEM_BUS.transaction_success();
    else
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
    uint8_t _status[4];
    _status[0] = DISK_DRIVE_STATUS_CLEAR;
    // A 1050 reports enhanced density without double density.
    if (_percom.sectorsPerTrack == 26)
        _status[0] |= DISK_DRIVE_STATUS_ENHANCED_DENSITY;
    else if (sectorSize() > 128)
        _status[0] |= DISK_DRIVE_STATUS_DOUBLE_DENSITY;
    if (_percom.numSides == 1)
        _status[0] |= DISK_DRIVE_STATUS_DOUBLE_SIDED;
    _status[1] = ~_controllerStatus;
    _status[2] = FORMAT_TIMEOUT_810;
    _status[3] = 0x00;

    if (realTime())
    {
        // Only an 810 reports its motor running.
        if (is810())
            _status[0] |= DISK_DRIVE_STATUS_MOTOR_RUNNING;
        if (sectorSize() == 256)
            _status[2] = FORMAT_TIMEOUT_XF551;
    }

    if (_media->isReadOnly())
    {
        _status[0] |= DISK_DRIVE_STATUS_WRITE_PROTECT_ERROR;
        _status[1] &= ~DISK_CTRL_STATUS_WRITE_PROTECT_ERROR;
    }

    Debug_printf("response: 0x%02x, 0x%02x, 0x%02x\n", _status[0], _status[1], _status[2]);

    SYSTEM_BUS.transaction_send(_status, sizeof(_status), false);
}

// A drive answers a format with a sector-long list of bad sectors ending in $FFFF. The
// image is left as it is.
void sioDisk::sio_format()
{
    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);

    Debug_print("disk FORMAT\n");

    std::fill(_sectorBuffer.begin(), _sectorBuffer.end(), 0);
    u16le_t *badSectors = reinterpret_cast<u16le_t *>(_sectorBuffer.data());
    badSectors[0] = BAD_SECTOR_LIST_END;

    // An image that says where its sectors are is copy-protected, and can't be formatted.
    SYSTEM_BUS.transaction_send(_sectorBuffer.data(), sectorSize(),
                                _media->isReadOnly() || _media->recordsPositions());
}

void sioDisk::sio_read_percom_block()
{
    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);

    Debug_print("disk READ PERCOM BLOCK\n");

    SYSTEM_BUS.transaction_send(&_percom, sizeof(_percom), false);
}

void sioDisk::sio_write_percom_block()
{
    SYSTEM_BUS.transaction_accept(TRANS_STATE::WILL_GET);

    Debug_print("disk WRITE PERCOM BLOCK\n");

    PercomBlock block;
    if (SYSTEM_BUS.transaction_get(&block, sizeof(block)).is_error())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

    _percom = block;
    SYSTEM_BUS.transaction_success();
}

mediatype_t sioDisk::entryType(const std::string &filename)
{
    if (Media::matchExtension(filename, {".cas"}).has_value())
        return MEDIATYPE_CAS;
    if (Media::matchExtension(filename, {".wav"}).has_value())
        return MEDIATYPE_WAV;
    return Formats::entryType(filename);
}

error_is_true sioDisk::mount(fnFile *fileh, const char *filename, uint32_t disksize,
                             disk_access_flags_t access_mode, fujiHost *host)
{
    Debug_print("disk MOUNT\n");

    unmount();

    std::string path = filename != nullptr ? filename : "";
    mediatype_t type = entryType(path);
    if (type == MEDIATYPE_CAS || type == MEDIATYPE_WAV)
    {
        _is_tape = true;
        SYSTEM_BUS.platformFuji->cassette()->mount_cassette_file(fileh, disksize);
        RETURN_SUCCESS_AS_FALSE();
    }

    return mount_disk_media(fileh, path, access_mode, host);
}

// Unlike mount(), this doesn't hand a CAS or WAV to the cassette, so the
// cassette can call it without mounting itself again.
error_is_true sioDisk::mount_disk_media(fnFile *fileh, const std::string &path,
                                        disk_access_flags_t access_mode, fujiHost *host)
{
    releaseMedia();

    bool readOnly = !(access_mode & DISK_ACCESS_MODE_WRITE);
    _media = Formats::open<TrackMedia>(path, fileh, host, readOnly);
    if (_media == nullptr)
        RETURN_ERROR_AS_TRUE();

    resetDrive();
    _percom = describeDisk();
    device_active = true;
    RETURN_SUCCESS_AS_FALSE();
}

void sioDisk::releaseMedia()
{
    if (_media != nullptr)
    {
        _media->close();
        _media.reset();
    }
    _sectorBuffer = ByteBuffer();
    device_active = false;
}

sioDisk::~sioDisk()
{
    releaseMedia();
}

void sioDisk::unmount()
{
    Debug_print("disk UNMOUNT\n");

    // A tape has no media here: the cassette holds its file
    if (_is_tape)
    {
        _is_tape = false;
        SYSTEM_BUS.platformFuji->cassette()->umount_cassette_file();
        SYSTEM_BUS.platformFuji->cassette()->sio_disable_cassette();
    }

    releaseMedia();
}

success_is_true sioDisk::write_blank(fnFile *f, const NewDiskRequest &req)
{
    Debug_print("disk CREATE NEW IMAGE\n");

    return ATRMedia::create(f, req.sectorSize, req.numSectors);
}

// Process command
void sioDisk::sio_process(const FujiSIOPacket &packet)
{
    if (_media == nullptr)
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
            if (packet.command() == CMD::DISK_HSIO_STATUS && !allowsHighSpeed())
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
        if (allowsHighSpeed())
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
        if (allowsHighSpeed())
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
