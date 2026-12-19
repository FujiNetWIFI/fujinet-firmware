#include "AudioMixer.h"

#include <algorithm>
#include <limits>

namespace audio::detail
{
namespace
{
constexpr int32_t unity = Gain::unity;
constexpr int64_t mix_scale = int64_t{unity} * unity;
static_assert(max_workers <= std::numeric_limits<int32_t>::max() / (32768 * unity));

int16_t quantize(int64_t sample) noexcept
{
    const auto rounded = (sample + (sample < 0 ? -mix_scale / 2 : mix_scale / 2)) / mix_scale;
    return static_cast<int16_t>(std::clamp(rounded, int64_t{-32768}, int64_t{32767}));
}
} // namespace

void Mixer::Ramp::reset(Gain gain) noexcept
{
    _start = _target = gain.permille;
    _elapsed = _duration = 0;
}

void Mixer::Ramp::retarget(Gain gain, uint32_t frames) noexcept
{
    const auto target = gain.permille;
    if (target == _target)
        return;
    _start = scale_at(0);
    _target = target;
    _duration = frames;
    _elapsed = 0;
}

void Mixer::Ramp::advance(size_t frames) noexcept
{
    _elapsed += std::min<size_t>(frames, _duration - _elapsed);
}

int32_t Mixer::Ramp::scale_at(size_t frames) const noexcept
{
    if (frames >= _duration - _elapsed)
        return _target;
    const auto position = static_cast<uint32_t>(frames) + _elapsed;
    // Round the interpolated level down on both rising and falling ramps.
    return static_cast<int32_t>((int64_t{_start} * _duration +
                                 int64_t{_target - _start} * position) / _duration);
}

void Mixer::clear(size_t samples) noexcept
{
    std::fill_n(_sum.begin(), samples, 0);
}

void Mixer::add(ConstPcmBuffer input, const Ramp &gain) noexcept
{
    const auto channels = input.format.channels;
    size_t frame = 1;
    for (size_t offset = 0; offset < input.samples.size(); offset += channels, ++frame)
    {
        const auto level = gain.scale_at(frame);
        for (size_t channel = 0; channel < channels; ++channel)
            _sum[offset + channel] += input.samples[offset + channel] * level;
    }
}

void Mixer::output(PcmBuffer output, const Ramp &master) const noexcept
{
    const auto channels = output.format.channels;
    size_t frame = 1;
    for (size_t offset = 0; offset < output.samples.size(); offset += channels, ++frame)
    {
        const auto level = master.scale_at(frame);
        for (size_t channel = 0; channel < channels; ++channel)
            output.samples[offset + channel] = quantize(int64_t{_sum[offset + channel]} * level);
    }
}
} // namespace audio::detail
