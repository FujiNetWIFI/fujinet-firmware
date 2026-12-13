#ifndef HD20MEDIA_H
#define HD20MEDIA_H

// Macintosh disk images, read and written as 512-byte blocks. The name must be a
// disk image's, but which kind it is comes from the contents:
//
//   DiskCopy 4.2  An 84-byte header, then the data the header sizes.
//   Drive image   A Driver Descriptor Record ("ER") in block 0 and a partition
//                 map from block 1. Only the first Apple_HFS partition is
//                 presented; the HD20 protocol has no place for drivers.
//   Volume image  Anything else: a bare MFS or HFS volume, the whole file.

#include <string>

#include "BlockMedia.h"

class fujiHost;

constexpr uint16_t MAC_BLOCK_SIZE = 512;

enum class MacImageKind : uint8_t
{
    UNKNOWN,
    VOLUME,
    DRIVE,
    DC42,
};

enum class MacFileSystem : uint8_t
{
    UNKNOWN,
    MFS,
    HFS,
};

// Whether the volume names a System Folder the Mac can start up from.
// BLESSED_NOW is a volume this mount had to bless.
enum class MacBootState : uint8_t
{
    UNKNOWN,
    NO_SYSTEM,
    UNBLESSED,
    BLESSED,
    BLESSED_NOW,
};

// What the volume header says, for the web UI.
struct MacVolumeInfo
{
    MacImageKind kind = MacImageKind::UNKNOWN;
    MacFileSystem fileSystem = MacFileSystem::UNKNOWN;
    MacBootState boot = MacBootState::UNKNOWN;
    std::string name; // Mac Roman
    // The volume claims more blocks than the image holds.
    bool truncated = false;
};

class HD20Media : public BlockMedia
{
public:
    static constexpr const char *extensions[] = {".dsk", ".img", ".image", ".dc42"};

    HD20Media(const std::string &path, fnFile *handle, fujiHost * /*host*/, bool readOnly,
              int /*archiveEntry*/)
        : BlockMedia(path, handle), _readOnly(readOnly) {}

    // A volume has no tracks.
    uint8_t sideCount() const override { return 0; }
    uint16_t cylinderCount() const override { return 0; }
    uint32_t blockCount() const override { return _blockCount; }
    uint16_t blockSize(uint32_t block) const override
    {
        return block < _blockCount ? MAC_BLOCK_SIZE : 0;
    }

    error_is_true writeBlock(uint32_t block, const ByteBuffer &buffer) override;

    bool isReadOnly() const override { return _readOnly; }
    const MacVolumeInfo &volumeInfo() const { return _info; }
    // How many disk images the mounted file holds
    virtual int imageCount() const { return 1; }

protected:
    bool _readOnly;
    uint32_t _blockCount = 0;
    MacVolumeInfo _info;

    error_is_true attach() override;
    // The part of attach() subclasses share: finds the volume in _fileh and reads it
    error_is_true attachVolume();
    error_is_true blockToOffset(uint32_t block, uint32_t &offset) const override;

private:
    uint32_t _dataOffset = 0;

    success_is_true findDC42(const ByteBuffer &block0);
    success_is_true findHFSPartition();
    void readVolumeHeader();
    void blessSystemFolder();
    uint32_t findSystemFolder(uint32_t catalogBlock, uint32_t catalogBlocks);
};

#endif /* HD20MEDIA_H */
