#include "AudioToneProducer.h"

#include <algorithm>
#include <new>

#include "AudioByteReader.h"

namespace audio
{
namespace
{
class ToneProducer final : public PcmProducer
{
public:
    explicit ToneProducer(const Tone &tone) noexcept : _tone(tone), _remaining(tone.frames) {}

    ProducerOpen open(std::string_view, const Operation &operation) noexcept override
    {
        const auto status = detail::operation_status(operation);
        if (status.flow != Flow::Data)
            return detail::opening_result(status);
        if (_tone.format.rate == 0 || _tone.format.channels == 0 ||
            _tone.format.channels > max_block_samples ||
            _tone.format.encoding != SampleEncoding::Signed16 || _tone.frequency == 0 ||
            uint64_t{_tone.frequency} * 2 >= _tone.format.rate || _tone.amplitude <= 0)
            return {Error::Invalid, {}, {}};
        _opened = true;
        return {Error::None, _tone.format, _remaining};
    }

    Transfer read(PcmBuffer output, const Operation &operation) noexcept override
    {
        const auto status = detail::operation_status(operation);
        if (status.flow != Flow::Data)
            return status;
        if (!_opened || output.format != _tone.format ||
            output.samples.size() < _tone.format.channels)
            return {Flow::Failure, 0, Error::Invalid};
        const size_t capacity = std::min(output.samples.size(), max_block_samples) /
                                _tone.format.channels;
        const size_t frames = _remaining
            ? static_cast<size_t>(std::min<uint64_t>(*_remaining, capacity)) : capacity;
        if (frames == 0)
            return {Flow::End, 0, Error::None, {}, MediaIntegrity::FramingComplete};
        for (size_t frame = 0; frame < frames; ++frame)
        {
            const auto slope = std::min(_phase, _tone.format.rate - _phase);
            const auto sample = static_cast<int16_t>(
                int64_t{4} * _tone.amplitude * slope / _tone.format.rate - _tone.amplitude);
            std::fill_n(output.samples.data() + frame * _tone.format.channels,
                        _tone.format.channels, sample);
            _phase = static_cast<uint32_t>((uint64_t{_phase} + _tone.frequency) % _tone.format.rate);
        }
        if (_remaining)
            *_remaining -= frames;
        return {Flow::Data, frames};
    }

private:
    Tone _tone;
    std::optional<uint64_t> _remaining;
    uint32_t _phase = 0;
    bool _opened = false;
};
} // namespace

ProducerAdapter tone_producer(const Tone &tone) noexcept
{
    return {{0, 0, 0, sizeof(ToneProducer), 0, 1},
            [](const void *context) noexcept -> std::unique_ptr<PcmProducer> {
                return std::unique_ptr<PcmProducer>(
                    new (std::nothrow) ToneProducer(*static_cast<const Tone *>(context)));
            },
            &tone};
}
} // namespace audio
