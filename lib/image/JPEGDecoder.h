#ifndef JPEG_DECODER_H
#define JPEG_DECODER_H

#include "ImageDecoder.h"

// Baseline JPEG through TJpgDec and its built-in 1/2, 1/4 and 1/8 scaling. Anything TJpgDec
// would refuse (progressive, grayscale, other chroma sampling) goes to JPEGReducedDecoder.
class JPEGDecoder : public ImageDecoder
{
public:
    IMAGE_ERROR decode(ImageReader &reader, RowSink &sink) override;
};

#endif // JPEG_DECODER_H
