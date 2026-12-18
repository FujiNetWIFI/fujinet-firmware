#include "AudioPCMConverter.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "AudioByteReader.h"

namespace audio::detail
{
namespace
{
bool valid_mapping(Format input, Format output, ChannelMap channels) noexcept
{
    switch (channels)
    {
    case ChannelMap::Preserve:
        return input.channels == output.channels;
    case ChannelMap::Mono:
        return output.channels == 1 && (input.channels == 1 || input.channels == 2);
    case ChannelMap::DuplicateMono:
        return input.channels == 1 && output.channels == 2;
    case ChannelMap::AverageStereo:
    case ChannelMap::Left:
    case ChannelMap::Right:
        return input.channels == 2 && output.channels == 1;
    }
    return false;
}

bool valid_rate(uint32_t rate) noexcept
{
    return rate >= 8000 && rate <= 192000;
}
} // namespace

Error PCMConverter::configure(Format input, Format output, ChannelMap channels) noexcept
{
    if (!input.rate || !output.rate || !input.channels || !output.channels ||
        input.encoding != SampleEncoding::Signed16 || output.encoding != SampleEncoding::Signed16 ||
        !valid_mapping(input, output, channels))
        return Error::Unsupported;
    if ((input != output || channels != ChannelMap::Preserve) &&
        (input.channels > 2 || output.channels > 2 ||
         (input.rate != output.rate && (!valid_rate(input.rate) || !valid_rate(output.rate)))))
        return Error::Unsupported;
    _input = input;
    _output = output;
    _channels = channels == ChannelMap::Mono
        ? (input.channels == 1 ? ChannelMap::Preserve : ChannelMap::AverageStereo) : channels;
    _cursor = 0;
    _available = 0;
    _terminal.reset();
    _have_current = false;
    _have_next = false;
    _advance = false;
    _phase = 0;
    _input_left = 0;
    _covered = 0;
    _sum = {};
    _filter_primed = false;
    if (_input.rate > _output.rate)
        configure_filter();
    return Error::None;
}

Transfer PCMConverter::read(PcmProducer &producer, PcmBuffer output,
                            const Operation &operation) noexcept
{
    if (!_output.channels || output.format != _output ||
        output.samples.size() < _output.channels)
        return {Flow::Failure, 0, Error::Invalid};
    const auto status = operation_status(operation);
    if (status.flow == Flow::Cancelled)
        return status;
    if (_terminal && _terminal->flow == Flow::Failure)
        return *_terminal;
    if (status.flow != Flow::Data)
        return status;
    if (_input == _output && _channels == ChannelMap::Preserve)
        return pull(producer, output, operation);
    if (_input.rate == _output.rate)
        return map_rate_matched(producer, output, operation);

    const size_t capacity = output.samples.size() / _output.channels;
    constexpr size_t deadline_check_frames = 16;
    for (size_t index = 0; index < capacity; ++index)
    {
        if (operation.cancelled())
            return {Flow::Cancelled};
        // Source pulls check their own deadlines. Bound work between checks for cached PCM.
        const bool expired = (index + 1) % deadline_check_frames == 0 && operation.expired();
        Frame frame{};
        const auto result = expired ? Transfer{Flow::Failure, 0, Error::Timeout}
            : _input.rate > _output.rate ? downsample(producer, frame, operation)
                                         : interpolate(producer, frame, operation);
        if (result.flow == Flow::Cancelled || operation.cancelled())
            return {Flow::Cancelled};
        if (result.flow != Flow::Data)
        {
            if (result.flow == Flow::Failure)
                _terminal = result;
            return index ? Transfer{Flow::Data, index} : result;
        }
        std::copy_n(frame.begin(), _output.channels,
                    output.samples.begin() + index * _output.channels);
    }
    if (operation.expired())
        _terminal = Transfer{Flow::Failure, 0, Error::Timeout};
    return {Flow::Data, capacity};
}

Transfer PCMConverter::pull(PcmProducer &producer, PcmBuffer output,
                            const Operation &operation) noexcept
{
    auto result = producer.read(output, operation);
    if (operation.cancelled() || result.flow == Flow::Cancelled)
        return {Flow::Cancelled};
    if (result.flow != Flow::Failure && operation.expired())
        return {Flow::Failure, 0, Error::Timeout};
    const auto capacity = output.samples.size() / output.format.channels;
    if (result.flow == Flow::Data ? result.count == 0 || result.count > capacity
                                 : result.count != 0)
        return {Flow::Failure, 0, Error::Decode};
    return result;
}

Transfer PCMConverter::map_rate_matched(PcmProducer &producer, PcmBuffer output,
                                      const Operation &operation) noexcept
{
    const auto capacity = output.samples.size() / _output.channels;
    size_t written = 0;
    while (written < capacity)
    {
        auto result = operation_status(operation);
        if (result.flow == Flow::Data && _cursor == _available)
        {
            result = _terminal ? *_terminal : pull(producer, {_input, _staging}, operation);
            if (result.flow == Flow::Data)
            {
                _cursor = 0;
                _available = result.count;
            }
        }
        if (result.flow == Flow::Cancelled)
            return result;
        if (result.flow != Flow::Data)
        {
            if (result.flow != Flow::WouldBlock)
                _terminal = result;
            return written ? Transfer{Flow::Data, written} : result;
        }
        const auto count = std::min(capacity - written, _available - _cursor);
        const auto input = std::span(_staging).subspan(_cursor * _input.channels);
        const auto target = output.samples.subspan(written * _output.channels);
        switch (_channels)
        {
        case ChannelMap::DuplicateMono:
            for (size_t frame = 0; frame < count; ++frame)
                target[frame * 2 + 1] = target[frame * 2] = input[frame];
            break;
        case ChannelMap::AverageStereo:
            for (size_t frame = 0; frame < count; ++frame)
                target[frame] = (static_cast<int32_t>(input[frame * 2]) + input[frame * 2 + 1]) / 2;
            break;
        case ChannelMap::Left:
        case ChannelMap::Right:
        {
            const size_t channel = _channels == ChannelMap::Right ? 1 : 0;
            for (size_t frame = 0; frame < count; ++frame)
                target[frame] = input[frame * 2 + channel];
            break;
        }
        case ChannelMap::Mono:
        case ChannelMap::Preserve:
            return {Flow::Failure, 0, Error::Invalid};
        }
        _cursor += count;
        written += count;
    }
    if (operation.cancelled())
        return {Flow::Cancelled};
    if (operation.expired())
        _terminal = Transfer{Flow::Failure, 0, Error::Timeout};
    return {Flow::Data, written};
}

Transfer PCMConverter::next_input(PcmProducer &producer, Frame &frame,
                                  const Operation &operation) noexcept
{
    if (_cursor == _available)
    {
        const auto status = operation_status(operation);
        if (status.flow != Flow::Data)
            return status;
        if (_terminal)
            return *_terminal;
        const size_t capacity = _staging.size() / _input.channels;
        const auto result = pull(producer,
                                 {_input, std::span(_staging).first(capacity * _input.channels)},
                                 operation);
        if (result.flow != Flow::Data)
        {
            if (result.flow != Flow::WouldBlock)
                _terminal = result;
            return result;
        }
        _cursor = 0;
        _available = result.count;
    }

    const size_t index = _cursor++ * _input.channels;
    const int16_t left = _staging[index];
    const int16_t right = _input.channels == 2 ? _staging[index + 1] : left;
    switch (_channels)
    {
    case ChannelMap::Preserve:
    case ChannelMap::DuplicateMono:
        frame = {left, right};
        break;
    case ChannelMap::Mono:
    case ChannelMap::AverageStereo:
        frame[0] = static_cast<int16_t>((static_cast<int32_t>(left) + right) / 2);
        break;
    case ChannelMap::Left:
        frame[0] = left;
        break;
    case ChannelMap::Right:
        frame[0] = right;
        break;
    }
    return {Flow::Data};
}

Transfer PCMConverter::interpolate(PcmProducer &producer, Frame &frame,
                                   const Operation &operation) noexcept
{
    if (_input.rate == _output.rate)
        return next_input(producer, frame, operation);

    if (_advance || !_have_current)
    {
        if (_have_next)
        {
            _current = _next;
            _have_next = false;
        }
        else
        {
            const auto result = next_input(producer, _current, operation);
            if (result.flow != Flow::Data)
                return result;
        }
        _advance = false;
        _have_current = true;
    }
    if (_phase && !_have_next)
    {
        const auto result = next_input(producer, _next, operation);
        if (result.flow != Flow::Data && result.flow != Flow::End)
            return result;
        _have_next = result.flow == Flow::Data;
    }
    frame = _current;
    if (_phase && _have_next)
    {
        for (size_t channel = 0; channel < _output.channels; ++channel)
        {
            if (_output.rate <= UINT16_MAX)
            {
                // The convex weighted sum fits signed 32 bits at these output rates.
                const auto rate = static_cast<int32_t>(_output.rate);
                const auto phase = static_cast<int32_t>(_phase);
                frame[channel] = static_cast<int16_t>(
                    (_current[channel] * (rate - phase) + _next[channel] * phase) / rate);
            }
            else
                frame[channel] = static_cast<int16_t>(
                    (static_cast<int64_t>(_current[channel]) * (_output.rate - _phase) +
                     static_cast<int64_t>(_next[channel]) * _phase) / _output.rate);
        }
    }
    _phase += _input.rate;
    if (_phase >= _output.rate)
    {
        _phase -= _output.rate;
        _advance = true;
    }
    return {Flow::Data};
}

void PCMConverter::configure_filter() noexcept
{
    // Butterworth sections in ascending Q. Prewarp at 68% of output Nyquist.
    constexpr std::array damping{1.9828897f, 1.8477591f, 1.5867066f,
                                 1.2175229f, 0.7653669f, 0.2610524f};
    const float ratio = static_cast<float>(_output.rate) / static_cast<float>(_input.rate);
    const float warped = std::tan(std::numbers::pi_v<float> * 0.34f * ratio);
    const float squared = warped * warped;
    for (size_t index = 0; index < _filter.size(); ++index)
    {
        const float damped = warped * damping[index];
        const float normal = 1.0f / (1.0f + damped + squared);
        auto &section = _filter[index];
        section.feed = squared * normal;
        section.feedback_first = 2.0f * (squared - 1.0f) * normal;
        section.feedback_second = (1.0f - damped + squared) * normal;
    }
}

void PCMConverter::prime_filter() noexcept
{
    // Extend the first sample backwards to start at DC steady state.
    for (auto &section : _filter)
    {
        for (size_t channel = 0; channel < _output.channels; ++channel)
        {
            const float input = _current[channel];
            const float feed = section.feed * input;
            section.first[channel] = input - feed;
            section.second[channel] = feed - section.feedback_second * input;
        }
    }
    _filter_primed = true;
}

void PCMConverter::filter_input() noexcept
{
    if (!_filter_primed)
        prime_filter();
    for (size_t channel = 0; channel < _output.channels; ++channel)
        _filtered[channel] = _current[channel];
    for (auto &section : _filter)
    {
        for (size_t channel = 0; channel < _output.channels; ++channel)
        {
            const float input = _filtered[channel];
            const float feed = section.feed * input;
            const float output = feed + section.first[channel];
            section.first[channel] = 2.0f * feed - section.feedback_first * output +
                                     section.second[channel];
            section.second[channel] = feed - section.feedback_second * output;
            _filtered[channel] = output;
        }
    }
}

Transfer PCMConverter::downsample(PcmProducer &producer, Frame &frame,
                                  const Operation &operation) noexcept
{
    // An output interval integrates the overlapping native frames in integer ticks.
    while (_covered < _input.rate)
    {
        if (_input_left == 0)
        {
            const auto result = next_input(producer, _current, operation);
            if (result.flow == Flow::End && _covered)
                break;
            if (result.flow != Flow::Data)
                return result;
            filter_input();
            _input_left = _output.rate;
        }
        const auto width = std::min(_input_left, _input.rate - _covered);
        for (size_t channel = 0; channel < _output.channels; ++channel)
            _sum[channel] += _filtered[channel] * static_cast<float>(width);
        _input_left -= width;
        _covered += width;
    }
    for (size_t channel = 0; channel < _output.channels; ++channel)
    {
        const float sample = _sum[channel] / static_cast<float>(_covered);
        frame[channel] = static_cast<int16_t>(
            std::clamp(std::round(sample), -32768.0f, 32767.0f));
    }
    _sum = {};
    _covered = 0;
    return {Flow::Data};
}
} // namespace audio::detail
