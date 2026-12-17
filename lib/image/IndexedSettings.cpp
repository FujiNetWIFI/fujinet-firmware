#include "IndexedSettings.h"

namespace
{
// A palette used as it stands goes to the ditherer whole.
constexpr int kMaxFixedColors = Dither::kMaxColors;
} // namespace

int IndexedSettings::pickCount() const
{
    if (layout == PIXEL_LAYOUT::BIT_PLANES)
        return colors;
    return background ? colors - 1 : colors;
}

int IndexedSettings::displayedCount() const
{
    if (!isChoosingColors())
        return palette.count();
    return layout == PIXEL_LAYOUT::BIT_PLANES ? colors + 1 : colors;
}

int IndexedSettings::valueBits() const
{
    const int values = displayedCount();
    if (values <= 2)
        return 1;
    return values <= 4 ? 2 : 4;
}

IMAGE_ERROR IndexedSettings::resolve()
{
    if (layout == PIXEL_LAYOUT::BIT_PLANES && !background)
        background = 0;
    if (background && *background >= palette.count())
        return IMAGE_ERROR::UNSUPPORTED;

    if (!isChoosingColors())
    {
        if (palette.count() > kMaxFixedColors)
            return IMAGE_ERROR::UNSUPPORTED;
        return layout == PIXEL_LAYOUT::PACKED && background ? IMAGE_ERROR::UNSUPPORTED
                                                            : IMAGE_ERROR::NONE;
    }

    const int available = palette.offered() - (background ? 1 : 0);
    if (colors > palette.offered() || pickCount() > available)
        return IMAGE_ERROR::UNSUPPORTED;
    return displayedCount() > Dither::kMaxColors ? IMAGE_ERROR::UNSUPPORTED
                                                 : IMAGE_ERROR::NONE;
}
