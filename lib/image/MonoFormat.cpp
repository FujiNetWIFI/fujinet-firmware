#include "MonoFormat.h"

#include "Dither.h"
#include "GrayMap.h"

#include <charconv>
#include <cctype>

namespace
{
constexpr int kMaxDimension = 2048;
const uint8_t kLevelsMono[2] = {0, 255};

IMAGE_ERROR parse_dimension(std::string_view text, int &dimension)
{
    int parsed = 0;
    auto [end, status] = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (status != std::errc() || end != text.data() + text.size() || parsed < 1
        || parsed > kMaxDimension)
        return IMAGE_ERROR::UNSUPPORTED;
    dimension = parsed;
    return IMAGE_ERROR::NONE;
}
} // namespace

IMAGE_ERROR MonoFormat::setOption(std::string_view name, std::string_view value)
{
    if (name == "contrast" && value.empty())
    {
        _contrast = true;
        return IMAGE_ERROR::NONE;
    }
    if (name != "size")
        return ScreenFormat::setOption(name, value);

    size_t cross = 0;
    while (cross < value.size() && std::tolower(static_cast<unsigned char>(value[cross])) != 'x')
        cross++;
    if (cross == value.size())
        return IMAGE_ERROR::UNSUPPORTED;
    int width = 0, height = 0;
    IMAGE_ERROR error = parse_dimension(value.substr(0, cross), width);
    if (error == IMAGE_ERROR::NONE)
        error = parse_dimension(value.substr(cross + 1), height);
    if (error != IMAGE_ERROR::NONE)
        return error;
    _width = width;
    _height = height;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR MonoFormat::render(Canvas &canvas, Rect content, ImagePacket &out)
{
    const size_t frameBytes = static_cast<size_t>((canvas.width() + 7) / 8) * canvas.height();
    IMAGE_ERROR error = out.allocate(frameBytes);
    if (error != IMAGE_ERROR::NONE)
        return error;
    GrayMap map(canvas, content, _contrast);
    return Dither::gray(canvas, map, kLevelsMono, 2, 1, out.data.get());
}
