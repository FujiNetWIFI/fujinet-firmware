#ifndef DISK_H
#define DISK_H

#include "FujiDiskDrive.h"
#include "PercomBlock.h"
#include "mediatype.h"
#include "MediaFormats.h"

#include "disk/AltairDSK.h"
#include "disk/IMDDisk.h"
#include "disk/JV1Disk.h"
#include "disk/MSXDiskImage.h"
#include "disk/RawDisk.h"

#include <ctime>
#include <memory>

class fujiHost;

class rs232Disk : public FujiDiskDrive
{
public:
    // A .dsk file may be a JV1 or an Altair image, and its name doesn't show
    // which, so it lists as unknown.
    using Formats = MediaFormats<MEDIATYPE_UNKNOWN,
                                 MediaFormat<IMDDisk, MEDIATYPE_IMD>,
                                 MediaFormat<JV1Disk, MEDIATYPE_JV1>,
                                 MediaFormat<AltairDSK, MEDIATYPE_UNKNOWN>,
                                 MediaFormat<RawDisk, MEDIATYPE_IMG>>;

    // The DISK_STATUS bits still reported, as an Atari 810 or XF551 would.
    static constexpr uint8_t DRIVE_STATUS_WRITE_PROTECT = 0x08;
    static constexpr uint8_t DRIVE_STATUS_DOUBLE_DENSITY = 0x20;
    static constexpr uint8_t DRIVE_STATUS_DOUBLE_SIDED = 0x40;
    static constexpr uint8_t DRIVE_STATUS_ENHANCED_DENSITY = 0x80;
    static constexpr uint8_t CONTROLLER_STATUS_WRITE_PROTECT = 0x40;

private:
    time_t _mount_time = 0;

    void rs232_read(uint32_t sector);
    void rs232_write(uint32_t sector, bool verify);
    void rs232_format();
    void rs232_status(FujiStatusReq reqType);

    PercomBlock derivePercom();
    void rs232_read_percom_block();

protected:
    void rs232_process(const FujiBusPacket &packet) override;

public:
    rs232Disk();
    ~rs232Disk();

    error_is_true mount(fnFile *fileh, const char *filename, uint32_t disksize,
                        disk_access_flags_t access_mode, fujiHost *host = nullptr) override;
    void unmount() override;

    struct NewDiskRequest {
        u16le_t numSectors;
        u16le_t sectorSize;
        uint8_t hostSlot;
        uint8_t deviceSlot;
        char filename[MAX_FILENAME_LEN];
    } __attribute__((packed));
    success_is_true write_blank(fnFile *f, const NewDiskRequest &req);

    // A formatted MSX disk; numBlocks is in 512-byte sectors.
    struct NewDiskTypedRequest {
        uint8_t hostSlot;
        uint8_t deviceSlot;
        uint8_t createType;
        u32le_t numBlocks;
        char filename[MAX_FILENAME_LEN];
    } __attribute__((packed));
    success_is_true write_blank(fnFile *f, const NewDiskTypedRequest &req);

    time_t mount_time() { return _mount_time; }
};

#endif
