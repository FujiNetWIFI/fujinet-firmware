#ifndef DISK_H
#define DISK_H

#include "FujiDiskDrive.h"
#include "fujiHost.h"
#include "MediaFormats.h"
#include "PercomBlock.h"
#include "diskStatus.h"
#include "mediatype.h"
#include "disk/ATRMedia.h"
#include "disk/ATXMedia.h"
#include "disk/TrackXlate.h"
#include "disk/XEXMedia.h"
#include "global_types.h"

#include <cstdint>
#include <optional>
#include <string>

// An Atari disk drive. The disk turns, the head takes time to move, and a bad sector is
// retried. Protected programs time the drive, so a disk that says where its sectors are
// is read as slowly as a real 810 or 1050 would. Any other disk is read at full speed.
class sioDisk : public FujiDiskDrive
{
public:
    using Formats = MediaFormats<MEDIATYPE_UNKNOWN,
                                 MediaFormat<ATXMedia, MEDIATYPE_ATX>,
                                 MediaFormat<TrackXlate<XEXMedia>, MEDIATYPE_XEX>,
                                 MediaFormat<TrackXlate<ATRMedia>, MEDIATYPE_ATR>>;

private:
    bool _is_tape = false; // this slot holds a CAS/WAV image: it belongs to the cassette
    // What PERCOM READ sends. The computer can replace it with PERCOM WRITE.
    PercomBlock _percom = {};

    // The drive's own memory. It also holds what the computer writes.
    ByteBuffer _sectorBuffer;
    uint8_t _controllerStatus = 0;
    uint16_t _cylinder = 0; // where the head is
    uint64_t _startTime = 0; // when position 0 passed the head

    void resetDrive();
    PercomBlock describeDisk() const;
    void releaseMedia();
    bool realTime() const { return _media->recordsPositions(); }
    bool allowsHighSpeed() const { return !realTime(); }
    bool is810() const;
    uint16_t sectorSize() const;
    uint16_t sectorSize(uint16_t sectorNum) const;
    CHS locate(uint16_t sectorNum) const;

    uint16_t headPosition() const;
    void driveDelay(uint32_t microseconds);
    void waitFullRotation();
    void waitHeadPosition(uint16_t pos);
    void moveHead(uint16_t cylinder);
    std::optional<size_t> nearestCopy(const CHS &place) const;
    void readCopy(const CHS &place, size_t index, uint16_t size);
    error_is_true readSector(uint16_t sectorNum);
    error_is_true writeSector(uint16_t sectorNum);

    void sio_read(const FujiSIOPacket &packet);
    void sio_write(const FujiSIOPacket &packet);
    void sio_format();
    void sio_status(const FujiSIOPacket &packet) override;

    void sio_read_percom_block();
    void sio_write_percom_block();

protected:
    void sio_process(const FujiSIOPacket &packet) override;

public:
    sioDisk();
    error_is_true mount(fnFile *fileh, const char *filename, uint32_t disksize,
                        disk_access_flags_t access_mode, fujiHost *host = nullptr) override;
    error_is_true mount_disk_media(fnFile *fileh, const std::string &path,
                                   disk_access_flags_t access_mode, fujiHost *host);
    void unmount() override;
    struct NewDiskRequest {
        u16le_t numSectors;
        u16le_t sectorSize;
        uint8_t hostSlot;
        uint8_t deviceSlot;
        char filename[MAX_FILENAME_LEN];
    } __attribute__((packed));
    success_is_true write_blank(fnFile *f, const NewDiskRequest &req);

    // Also recognizes tapes, which the cassette plays.
    static mediatype_t entryType(const std::string &filename);
    mediatype_t mediatype() const
    {
        return _media == nullptr ? MEDIATYPE_UNKNOWN : Formats::typeOf(*_media);
    }
    bool isMounted() const override { return _media != nullptr || _is_tape; }

    ~sioDisk();
};

#endif
