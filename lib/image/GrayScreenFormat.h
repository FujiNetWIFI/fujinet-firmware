#ifndef GRAY_SCREEN_FORMAT_H
#define GRAY_SCREEN_FORMAT_H

#include "ScreenFormat.h"

// A format drawn from a gray canvas. Takes "contrast": stretch the levels (1% cutoff).
class GrayScreenFormat : public ScreenFormat
{
public:
    CANVAS_KIND canvasKind() const override { return CANVAS_KIND::GRAY; }
    IMAGE_ERROR setOption(std::string_view name, std::string_view value) override;

protected:
    bool contrast() const { return _contrast; }

private:
    bool _contrast = false;
};

#endif // GRAY_SCREEN_FORMAT_H
