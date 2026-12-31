#ifndef EXIF_ORIENTATION_H
#define EXIF_ORIENTATION_H

#include "ImageError.h"
#include "ImageReader.h"
#include "Orientation.h"

#include <cstddef>

// Reads a JPEG APP1 segment's body to its end; sets orientation if it is EXIF and has one.
// TRUNCATED if the stream ends first; anything malformed inside the segment is ignored.
IMAGE_ERROR read_exif_orientation(ImageReader &reader, size_t bodyLen,
                                  Orientation &orientation);

#endif // EXIF_ORIENTATION_H
