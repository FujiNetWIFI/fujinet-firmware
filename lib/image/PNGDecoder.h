#ifndef PNG_DECODER_H
#define PNG_DECODER_H

#include "ImageDecoder.h"

// Streaming PNG: chunks go into tinfl and the scanlines are unfiltered as they come out.
// Adam7 images are buffered whole, up to kMaxInterlaceBytes.
class PNGDecoder : public ImageDecoder
{
public:
    IMAGE_ERROR decode(ImageReader &reader, RowSink &sink) override;
};

#endif // PNG_DECODER_H
