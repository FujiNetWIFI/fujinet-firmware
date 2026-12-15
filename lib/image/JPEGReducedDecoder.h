#ifndef JPEG_REDUCED_DECODER_H
#define JPEG_REDUCED_DECODER_H

#include "ImageDecoder.h"

// Baseline, extended-sequential and progressive Huffman JPEG with 1 or 3 components,
// decoded at k/8 resolution (k = 1, 2, 4, 8) so memory scales with the destination, not the
// source. The stream must start at SOI.
class JPEGReducedDecoder : public ImageDecoder
{
public:
    IMAGE_ERROR decode(ImageReader &reader, RowSink &sink) override;
};

#endif // JPEG_REDUCED_DECODER_H
