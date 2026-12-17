#ifndef PICTURE_FIT_H
#define PICTURE_FIT_H

#include "ImageError.h"
#include "PixelShape.h"
#include "Rect.h"

#include <cstdint>
#include <string_view>

// The output size of a description with no size.
constexpr int kDefaultPictureWidth = 160;
constexpr int kDefaultPictureHeight = 120;

enum class FIT_MODE : uint8_t
{
    FILL,    // stretch to the size, ignoring the aspect
    COVER,   // fill the size keeping the aspect, cutting the overflow
    CONTAIN, // the whole picture inside the size, black around it
    NONE,    // no scaling: one source pixel per output row
    SHRINK,  // contain, but never enlarged
};

// Where along one axis the picture sits when it is not the size of the canvas.
enum class ALIGN : uint8_t
{
    START,
    CENTER,
    END,
};

// The part of the picture that stays when the overflow is cut, and where a smaller one sits.
struct Anchor
{
    ALIGN horizontal = ALIGN::CENTER;
    ALIGN vertical = ALIGN::CENTER;

    bool operator==(const Anchor &) const = default;
};

// The output size in output pixels; 0 is a side that follows the aspect of the picture.
struct PictureSize
{
    int width = kDefaultPictureWidth;
    int height = kDefaultPictureHeight;

    bool operator==(const PictureSize &) const = default;
};

struct FitChoice
{
    FIT_MODE mode = FIT_MODE::COVER;
    Anchor anchor;

    bool operator==(const FitChoice &) const = default;
};

// Where a source picture lands: the output size, the rectangle the whole picture covers (which
// may extend past the output) and the part of that inside the output.
struct Placement
{
    int width = 0;
    int height = 0;
    Rect dest = {0, 0, 0, 0};
    Rect content = {0, 0, 0, 0};
};

IMAGE_ERROR parse_fit_mode(std::string_view text, FIT_MODE &mode);
IMAGE_ERROR parse_anchor(std::string_view text, Anchor &anchor);

// How a picture is made to fit the output, known before the picture is.
struct PictureFit
{
    PictureSize size;
    FitChoice choice;
    PixelShape pixel;

    // Places a picture of the source size; TOO_LARGE if a side of the output comes out past
    // the limit.
    IMAGE_ERROR place(int srcWidth, int srcHeight, Placement &placement) const;

    bool operator==(const PictureFit &) const = default;
};

#endif // PICTURE_FIT_H
