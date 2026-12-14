#ifndef HD20MEDIA_H
#define HD20MEDIA_H

// A bare MFS or HFS volume, the whole file, read and written as 512-byte blocks:
// what an HD20 holds. A subclass overrides findVolume() for a container that
// holds the volume behind something else, such as DiskCopy42Media's header.

#include <string>

#include "BlockMedia.h"

class fujiHost;

constexpr uint16_t MAC_BLOCK_SIZE = 512;
// The bytes a floppy keeps beside each block's data
constexpr uint16_t MAC_TAG_SIZE = 12;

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
    // A block's tags. Only some containers keep them; the rest read zeros and drop writes.
    virtual error_is_true readTags(uint32_t block, ByteBuffer &tags);
    virtual error_is_true writeTags(uint32_t block, const ByteBuffer &tags);

    bool isReadOnly() const override { return _readOnly; }
    const MacVolumeInfo &volumeInfo() const { return _info; }
    // How many disk images the mounted file holds
    virtual int imageCount() const { return 1; }

protected:
    static constexpr uint16_t DRIVER_DESCRIPTOR_SIGNATURE = 0x4552; // "ER"

    bool _readOnly;
    uint32_t _dataOffset = 0;
    uint32_t _blockCount = 0;
    MacVolumeInfo _info;

    error_is_true attach() override;
    error_is_true blockToOffset(uint32_t block, uint32_t &offset) const override;
    // Sets _dataOffset, _blockCount, and _info.kind from block 0 of the file
    virtual success_is_true findVolume(const ByteBuffer &block0);

private:
    // StuffItAdapter knows the archive's image is a disk image, whatever its name
    friend class StuffItAdapter;

    // attach() after the name check
    error_is_true attachVolume();
    void readVolumeHeader();
    void blessSystemFolder();
    uint32_t findSystemFolder(uint32_t catalogBlock, uint32_t catalogBlocks);
};

#endif /* HD20MEDIA_H */
