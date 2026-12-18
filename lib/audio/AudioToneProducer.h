#ifndef FUJINET_AUDIO_TONE_PRODUCER_H
#define FUJINET_AUDIO_TONE_PRODUCER_H

#include "AudioService.h"

namespace audio
{
struct Tone
{
    Format format;
    uint32_t frequency = 440;
    int16_t amplitude = 4096;
    std::optional<uint64_t> frames;
};

// The registered tone configuration outlives the domain.
ProducerAdapter tone_producer(const Tone &tone) noexcept;
} // namespace audio
#endif
