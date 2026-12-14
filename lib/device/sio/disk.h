#ifndef DISK_H
#define DISK_H

#include "FujiDiskDrive.h"

class sioDisk : public FujiDiskDrive
{
private:
    bool _is_tape = false; // this slot holds a CAS/WAV image: it belongs to the cassette, not to a MediaType

    void sio_read(const FujiSIOPacket &packet);
    void sio_write(const FujiSIOPacket &packet);
    void sio_format();
    void sio_status(const FujiSIOPacket &packet) override;

    void derive_percom_block(uint16_t numSectors);
    void sio_read_percom_block();
    void sio_write_percom_block();
    void dump_percom_block();

protected:
    void sio_process(const FujiSIOPacket &packet) override;

public:
    sioDisk();
    error_is_true mount(fnFile *fileh, const char *filename, uint32_t disksize,
                        disk_access_flags_t access_mode, fujiHost *host = nullptr) override;
    mediatype_t mount_disk_media(fnFile *f, const char *filename, uint32_t disksize,
                                 mediatype_t disk_type, disk_access_flags_t access_mode,
                                 fujiHost *host);
    void unmount() override;
    struct NewDiskRequest {
        u16le_t numSectors;
        u16le_t sectorSize;
        uint8_t hostSlot;
        uint8_t deviceSlot;
        char filename[MAX_FILENAME_LEN];
    } __attribute__((packed));
    success_is_true write_blank(fnFile *f, const NewDiskRequest &req);

    mediatype_t mediatype() { return _media == nullptr ? MEDIATYPE_UNKNOWN : _media->_disktype; };
    bool isMounted() const override { return _media != nullptr || _is_tape; }

    ~sioDisk();
};

#endif
