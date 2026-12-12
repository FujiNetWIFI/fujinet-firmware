#ifdef BUILD_APPLE
#ifndef DISK_H
#define DISK_H

#include "FujiDiskDrive.h"
#include "MediaFormats.h"
#include "mediatype.h"
#include "disk/Apple2MG.h"

class iwmDisk : public FujiDiskDrive
{
private:
    void prodos_encode_datetime(unsigned short *date_out, unsigned short *time_out);
    int prodos_write_block(fnFile *f, const unsigned char *buf);
    error_is_true prodos_write_boot_block(fnFile *f);
    error_is_true prodos_write_sos_block(fnFile *f);
    error_is_true prodos_write_directory_sectors(fnFile *f, uint16_t numBlocks, const char *label = nullptr);
    error_is_true prodos_write_bitmap(fnFile *f, uint16_t numBlocks);
    error_is_true prodos_write_data_blocks(fnFile *f, uint16_t numBlocks, long volume_start);

    // Convenience to return as BlockMedia instead of static_cast everywhere
    BlockMedia &spMedia() const { return static_cast<BlockMedia &>(*_media); }

protected:
    iwm_device_info_block_t create_dib_reply_packet() override;
    iwm_device_status_block_t create_status_reply_packet() override;

    void iwm_ctrl(const iwm_decoded_cmd_t &cmd) override;
    void iwm_readblock(const iwm_decoded_cmd_t &cmd) override;
    void iwm_writeblock(const iwm_decoded_cmd_t &cmd) override;
    void iwm_format(const iwm_decoded_cmd_t &cmd) override;

    char disk_num;

    /* Determine smartport type based on # of blocks */
    uint8_t smartport_device_type();

    uint8_t create_status();

public:
    using Formats = MediaFormats<MEDIATYPE_UNKNOWN, MediaFormat<Apple2MG, MEDIATYPE_PO>>;

    iwmDisk();
    // host reopens the image for a high-score block; may be nullptr.
    error_is_true mount(fnFile *fileh, const char *filename, uint32_t disksize,
                        disk_access_flags_t access_mode,
                        fujiHost *host = nullptr) override;
    void unmount() override;
    struct NewDiskRequest {
        uint8_t hostSlot;
        uint8_t deviceSlot;
        uint8_t headerType;
        u32le_t numBlocks;
        char filename[MAX_FILENAME_LEN];
    } __attribute__((packed));
    error_is_true write_blank(fnFile *f, const NewDiskRequest &req);

    void set_disk_number(char c) { disk_num = c; }
    char get_disk_number() { return disk_num; };
    ~iwmDisk();
};

#endif /* DISK_H */
#endif /* BUILD_APPLE */
