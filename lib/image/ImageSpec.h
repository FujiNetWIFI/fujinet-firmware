#ifndef IMAGE_SPEC_H
#define IMAGE_SPEC_H

#include "ImageError.h"
#include "IndexedFormat.h"
#include "IndexedSettings.h"
#include "PictureFit.h"
#include "ScreenFormat.h"
#include "image_formats.h"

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

    // Calls action(ScreenFormat &) with the format described, and returns its result.
    template <typename Action>
    IMAGE_ERROR withFormat(Action action) const
    {
        class ActionUser : public FormatUser
        {
        public:
            explicit ActionUser(Action &action) : _action(action) {}
            IMAGE_ERROR use(ScreenFormat &format) override { return _action(format); }

        private:
            Action &_action;
        };
        ActionUser user(action);
        return _runner(_output, user);
    }

    bool operator==(const ImageSpec &) const = default;

private:
    IndexedSettings _output;
    PictureFit _fit;
    FormatRunner _runner = run_with<IndexedFormat>;
};

#endif // IMAGE_SPEC_H
