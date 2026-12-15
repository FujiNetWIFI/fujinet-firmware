#ifndef IMAGE_CONVERSION_H
#define IMAGE_CONVERSION_H

#include "ImageError.h"
#include "ImagePacket.h"
#include "ImageSource.h"
#include "ScreenFormat.h"

#include <atomic>
#include <memory>
#include <string_view>

// One job from bytes to packet: sniff, decode, resample, render. Owns everything it
// allocates, and nothing is global, so two jobs can run at once.
class ImageConversion
{
public:
    ImageConversion(ImageSource &source, std::unique_ptr<ScreenFormat> format);

    // Runs to completion on the caller's thread. cancel is polled between source reads, by
    // making read() return 0 once it is set; the result is then CANCELLED.
    IMAGE_ERROR run(const std::atomic<bool> &cancel);

    // Valid after run() returned NONE.
    const uint8_t *data() const { return _packet.data.get(); }
    size_t size() const { return _packet.size; }
    ImagePacket takePacket() { return std::move(_packet); }

private:
    ImageSource &_source;
    std::unique_ptr<ScreenFormat> _format;
    ImagePacket _packet;
};

// Applies a query's comma list ("crop,contrast", "bg=148") to the format. Spaces around an
// item are ignored, and so are empty items; each item is name or name=value.
IMAGE_ERROR apply_image_options(ScreenFormat &format, std::string_view query);

#endif // IMAGE_CONVERSION_H
