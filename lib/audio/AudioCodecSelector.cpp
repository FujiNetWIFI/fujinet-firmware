#include "AudioCodecSelector.h"

#include <algorithm>

namespace audio::detail
{
static char ascii_lower(char value) noexcept
{
    return value >= 'A' && value <= 'Z' ? static_cast<char>(value - 'A' + 'a') : value;
}

static bool same_hint(std::string_view left, std::string_view right) noexcept
{
    return std::ranges::equal(left, right, {}, ascii_lower, ascii_lower);
}

const CodecAdapter *select_codec(std::span<const CodecAdapter> candidates, SeekCapability seek,
                                 bool automatic, std::string_view locator, std::string_view mime,
                                 std::span<const uint8_t> prefix) noexcept
{
    const auto path = locator.substr(0, locator.find_first_of("?#"));
    const auto type = mime.substr(0, mime.find(';'));
    const CodecAdapter *selected = nullptr;
    unsigned best = 0;
    for (const auto &codec : candidates)
    {
        if ((codec.required_seek == SeekCapability::RandomAccess && seek != codec.required_seek) ||
            (codec.matches ? !codec.matches(prefix) : automatic))
            continue;
        const bool mime_matches = std::ranges::any_of(codec.mime_types, [&](auto hint) {
            return same_hint(type, hint);
        });
        const bool suffix_matches = !codec.extension.empty() && path.size() >= codec.extension.size() &&
            same_hint(path.substr(path.size() - codec.extension.size()), codec.extension);
        const unsigned score = (mime_matches ? 2u : 0u) + (suffix_matches ? 1u : 0u);
        if (!selected || score > best)
        {
            selected = &codec;
            best = score;
        }
    }
    return selected;
}
} // namespace audio::detail
