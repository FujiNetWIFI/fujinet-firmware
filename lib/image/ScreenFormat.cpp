#include "ScreenFormat.h"

IMAGE_ERROR ScreenFormat::setOption(std::string_view name, std::string_view value)
{
    if (name == "crop" && value.empty())
    {
        _crop = true;
        return IMAGE_ERROR::NONE;
    }
    return IMAGE_ERROR::UNSUPPORTED;
}
