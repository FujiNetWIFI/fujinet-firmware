#ifndef IMAGE_LIMITS_H
#define IMAGE_LIMITS_H

#include <cstddef>

// Download size, after which the source reads as end of stream.
constexpr size_t kMaxImageBytes = 16u << 20;
// Any width or height the converter is asked for or makes.
constexpr int kMaxImageDimension = 2048;
// PNG and GIF inflate at about 2 us per source pixel.
constexpr size_t kMaxSourcePixels = 4000000;
// Full-frame buffer for an interlaced PNG (RGB) or GIF (indices).
constexpr size_t kMaxInterlaceBytes = 1u << 20;
// JPEG coefficient buffer; the decoder lowers its resolution to fit first.
constexpr size_t kMaxJPEGCoefBytes = 3u << 19;
// TJpgDec work pool.
constexpr unsigned kJPEGPoolBytes = 3100;

#endif // IMAGE_LIMITS_H
