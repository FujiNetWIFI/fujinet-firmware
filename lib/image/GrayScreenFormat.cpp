#include "GrayScreenFormat.h"

IMAGE_ERROR GrayScreenFormat::setOption(std::string_view name, std::string_view value)
{
    if (name == "contrast" && value.empty())
    {
        _contrast = true;
        return IMAGE_ERROR::NONE;
    }
    return ScreenFormat::setOption(name, value);
}
