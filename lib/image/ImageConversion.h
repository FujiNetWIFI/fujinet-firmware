#ifndef IMAGE_CONVERSION_H
#define IMAGE_CONVERSION_H

#include "ImageError.h"
#include "ImagePacket.h"
#include "ImageSource.h"
#include "ImageSpec.h"

#include <atomic>
#include <utility>

// One job from bytes to packet: sniff, decode, resample, render. Owns everything it
// allocates, and nothing is global, so two jobs can run at once.
class ImageConversion
{
public:
    ImageConversion(ImageSource &source, const ImageSpec &spec);

    // Runs to completion on the caller's thread. cancel is polled between source reads, by
    // making read() return 0 once it is set; the result is then CANCELLED.
    IMAGE_ERROR run(const std::atomic<bool> &cancel);

    // Valid after run() returned NONE.
    const uint8_t *data() const { return _packet.data.get(); }
    size_t size() const { return _packet.size; }
    ImagePacket takePacket() { return std::move(_packet); }

private:
    IMAGE_ERROR convert(ScreenFormat &format, const std::atomic<bool> &cancel);

    ImageSource &_source;
    ImageSpec _spec;
    ImagePacket _packet;
};

#endif // IMAGE_CONVERSION_H
