#ifndef XEXMEDIA_H
#define XEXMEDIA_H

#include "BlockMedia.h"

class fujiHost;

// An Atari XEX program served as a read-only DOS 2 disk: the PicoBoot loader in
// the boot sectors, a directory holding only AUTORUN, and the program in
// sectors that each name the next.
class XEXMedia : public BlockMedia
{
public:
    // A program has no header to identify it, so only these names open.
    static constexpr const char *extensions[] = {".xex", ".com", ".bin"};

    XEXMedia(const std::string &path, fnFile *handle, fujiHost * /*host*/ = nullptr,
             bool /*readOnly*/ = true)
        : BlockMedia(path, handle) {}

    uint8_t sideCount() const override { return 1; }
    uint16_t cylinderCount() const override { return 1; }
    uint32_t blockCount() const override { return _sectorCount; }
    uint16_t blockSize(uint32_t block) const override;

    error_is_true readBlock(uint32_t block, ByteBuffer &buffer) override;

    bool isReadOnly() const override { return true; }

protected:
    error_is_true attach() override;

private:
    ByteBuffer _bootloader;
    uint32_t _sectorCount = 0;

    uint16_t programSectorCount() const;
    void readBootBlock(uint32_t block, ByteBuffer &buffer) const;
    void fillVTOC(ByteBuffer &buffer) const;
    void fillDirectory(ByteBuffer &buffer) const;
    error_is_true readProgramBlock(uint32_t block, ByteBuffer &buffer);
};

#endif /* XEXMEDIA_H */
