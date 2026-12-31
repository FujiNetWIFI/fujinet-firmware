#ifndef DISKCOPY42MEDIA_H
#define DISKCOPY42MEDIA_H

#include "HD20Media.h"

// A DiskCopy 4.2 image: an 84-byte header, then the volume at the length the
// header gives, then each block's tags if the image kept them.
class DiskCopy42Media : public HD20Media
{
public:
    // Only for directory entries: attach() still takes a DiskCopy image under any HD20Media name
    static constexpr const char *extensions[] = {".image", ".dc42"};

    using HD20Media::HD20Media;

    error_is_true readTags(uint32_t block, ByteBuffer &tags) override;
    error_is_true writeTags(uint32_t block, const ByteBuffer &tags) override;

protected:
    success_is_true findVolume(const ByteBuffer &block0) override;

private:
    uint32_t _tagOffset = 0; // 0 for an image without tags

    error_is_true seekTags(uint32_t block);
};

#endif /* DISKCOPY42MEDIA_H */
