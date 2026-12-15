#include "ImageError.h"

const char *image_error_name(IMAGE_ERROR error)
{
    switch (error)
    {
    case IMAGE_ERROR::NONE: return "NONE";
    case IMAGE_ERROR::NOT_AN_IMAGE: return "NOT_AN_IMAGE";
    case IMAGE_ERROR::UNSUPPORTED: return "UNSUPPORTED";
    case IMAGE_ERROR::CORRUPT: return "CORRUPT";
    case IMAGE_ERROR::TRUNCATED: return "TRUNCATED";
    case IMAGE_ERROR::NO_MEMORY: return "NO_MEMORY";
    case IMAGE_ERROR::TOO_LARGE: return "TOO_LARGE";
    case IMAGE_ERROR::CANCELLED: return "CANCELLED";
    }
    return "?";
}
