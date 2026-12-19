#ifndef FUJINET_AUDIO_PCM_CONVERTER_H
#define FUJINET_AUDIO_PCM_CONVERTER_H

#include "AudioPcm.h"

namespace audio::detail
{
class PCMConverter
{
public:
    Error configure(Format input, Format output, ChannelMap channels) noexcept;
    Transfer read(PcmProducer &producer, PcmBuffer output, const Operation &operation) noexcept;

private:
    using Frame = std::array<int16_t, 2>;
    using FilterFrame = std::array<float, 2>;

    struct Biquad
    {
        float feed = 0;
        float feedback_first = 0;
        float feedback_second = 0;
        FilterFrame first{};
        FilterFrame second{};
    };

    Transfer pull(PcmProducer &producer, PcmBuffer output, const Operation &operation) noexcept;
    Transfer map_rate_matched(PcmProducer &producer, PcmBuffer output,
                              const Operation &operation) noexcept;
    Transfer next_input(PcmProducer &producer, Frame &frame, const Operation &operation) noexcept;
    Transfer interpolate(PcmProducer &producer, Frame &frame,
                         const Operation &operation) noexcept;
    Transfer downsample(PcmProducer &producer, Frame &frame, const Operation &operation) noexcept;
    void configure_filter() noexcept;
    void prime_filter() noexcept;
    void filter_input() noexcept;

    Format _input;
    Format _output;
    ChannelMap _channels = ChannelMap::Preserve;
    std::array<int16_t, 64> _staging{};
    size_t _cursor = 0;
    size_t _available = 0;
    std::optional<Transfer> _terminal;
    Frame _current{};
    Frame _next{};
    bool _have_current = false;
    bool _have_next = false;
    bool _advance = false;
    uint32_t _phase = 0;
    uint32_t _input_left = 0;
    uint32_t _covered = 0;
    std::array<Biquad, 6> _filter{};
    bool _filter_primed = false;
    FilterFrame _filtered{};
    FilterFrame _sum{};
};
} // namespace audio::detail
#endif
