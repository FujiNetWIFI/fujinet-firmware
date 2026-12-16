#ifndef IMAGE_SPEC_H
#define IMAGE_SPEC_H

#include "ImageError.h"
#include "IndexedSettings.h"
#include "PictureFit.h"
#include "ScreenFormat.h"

#include <memory>
#include <string_view>

// What a client asks for: the output description string, parsed and checked as a whole, so a
// bad one fails before any conversion starts. A default spec is what the empty string makes.
class ImageSpec
{
public:
    // Items separated by ';', arguments by ','. On any error the spec is left as it was.
    IMAGE_ERROR parse(std::string_view text);

    const PictureFit &fit() const { return _fit; }
    const IndexedSettings &output() const { return _output; }
    std::unique_ptr<ScreenFormat> makeFormat() const;

    bool operator==(const ImageSpec &) const = default;

private:
    IndexedSettings _output;
    PictureFit _fit;
};

#endif // IMAGE_SPEC_H
