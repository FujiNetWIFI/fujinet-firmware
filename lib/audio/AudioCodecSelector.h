#ifndef FUJINET_AUDIO_CODEC_SELECTOR_H
#define FUJINET_AUDIO_CODEC_SELECTOR_H

#include "AudioService.h"

namespace audio::detail
{
const CodecAdapter *select_codec(std::span<const CodecAdapter> candidates, SeekCapability seek,
                                 bool automatic, std::string_view locator, std::string_view mime,
                                 std::span<const uint8_t> prefix) noexcept;
} // namespace audio::detail
#endif
