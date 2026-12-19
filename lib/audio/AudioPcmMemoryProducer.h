#ifndef FUJINET_AUDIO_PCM_MEMORY_PRODUCER_H
#define FUJINET_AUDIO_PCM_MEMORY_PRODUCER_H

#include "AudioService.h"

namespace audio
{
struct PcmMemory
{
    Format format;
    std::span<const int16_t> samples;
};

// The descriptor and its interleaved sample storage outlive the domain.
ProducerAdapter memory_pcm_producer(const PcmMemory &memory) noexcept;
} // namespace audio
#endif
