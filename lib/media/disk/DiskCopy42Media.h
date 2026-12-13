#ifndef DISKCOPY42MEDIA_H
#define DISKCOPY42MEDIA_H

#include "HD20Media.h"

// A DiskCopy 4.2 image: an 84-byte header, then the volume, as long as the
// header says.
class DiskCopy42Media : public HD20Media
{
public:
    using HD20Media::HD20Media;

protected:
    success_is_true findVolume(const ByteBuffer &block0) override;
};

#endif /* DISKCOPY42MEDIA_H */
