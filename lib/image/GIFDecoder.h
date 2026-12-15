#ifndef GIF_DECODER_H
#define GIF_DECODER_H

#include "ImageDecoder.h"

// First frame only, streaming LZW. Rows are those of the logical screen; transparent pixels
// and everything outside the frame are black.
class GIFDecoder : public ImageDecoder
{
public:
    IMAGE_ERROR decode(ImageReader &reader, RowSink &sink) override;
};

#endif // GIF_DECODER_H
