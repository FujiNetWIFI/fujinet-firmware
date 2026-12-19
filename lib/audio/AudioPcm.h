#ifndef FUJINET_AUDIO_PCM_H
#define FUJINET_AUDIO_PCM_H

#include "AudioSource.h"

namespace audio
{
enum class ProducerStart
{
    Ready,
    WouldBlock
};

struct ProducerOpen
{
    Error error = Error::None;
    Format format;
    std::optional<uint64_t> length_frames;
    ProducerStart state = ProducerStart::Ready;
    SeekCapability seek = SeekCapability::Sequential;
};

class PcmProducer
{
public:
    virtual ~PcmProducer() = default;
    // Resume the same opening operation after WouldBlock.
    virtual ProducerOpen open(std::string_view locator,
                              const Operation &operation) noexcept = 0;
    // Data counts complete frames. A decoder propagates terminal source evidence.
    virtual Transfer read(PcmBuffer output, const Operation &operation) noexcept = 0;
    // Frame offsets are absolute in the native PCM format.
    virtual SeekResult seek_frames(uint64_t, const Operation &) noexcept { return {}; }
};

class Decoder : public PcmProducer
{
public:
    // Called once before open. The source remains alive through decoder destruction.
    virtual void bind(ByteSource &source) noexcept = 0;
};
} // namespace audio
#endif
