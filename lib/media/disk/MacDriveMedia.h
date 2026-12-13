#ifndef MACDRIVEMEDIA_H
#define MACDRIVEMEDIA_H

#include "HD20Media.h"

// An image of a whole Mac drive: a Driver Descriptor Record in block 0 and a
// partition map from block 1. Only the first Apple_HFS partition is served; the
// HD20 protocol has no place for drivers.
class MacDriveMedia : public HD20Media
{
public:
    using HD20Media::HD20Media;

protected:
    success_is_true findVolume(const ByteBuffer &block0) override;

private:
    success_is_true findHFSPartition();
};

#endif /* MACDRIVEMEDIA_H */
