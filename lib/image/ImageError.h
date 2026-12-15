#ifndef IMAGE_ERROR_H
#define IMAGE_ERROR_H

#include <cstdint>

enum class IMAGE_ERROR : uint8_t
{
    NONE,
    NOT_AN_IMAGE,
    UNSUPPORTED,
    CORRUPT,
    TRUNCATED,
    NO_MEMORY,
    TOO_LARGE,
    CANCELLED,
};

const char *image_error_name(IMAGE_ERROR error);

#endif // IMAGE_ERROR_H
