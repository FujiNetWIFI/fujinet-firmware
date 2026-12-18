#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "AudioPCMConverter.h"

namespace
{
using namespace audio;

class TestClock final : public Clock
{
public:
    Tick now() const noexcept override { return time; }
    Tick time = 0;
};

class ScriptedPCM final : public PcmProducer
{
public:
    ScriptedPCM(Format format, std::span<const int16_t> samples) : _format(format), _samples(samples)
    {
    }

    ProducerOpen open(std::string_view, const Operation &) noexcept override
    {
        return {Error::None, _format, _samples.size() / _format.channels};
    }

    Transfer read(PcmBuffer output, const Operation &operation) noexcept override
    {
        REQUIRE(output.format == _format);
        if (stall_every_read && !_waiting)
        {
            _waiting = true;
            return {Flow::WouldBlock};
        }
        _waiting = false;
        const size_t count = std::min(
            {_samples.size() - cursor, output.samples.size(), chunk_frames * _format.channels});
        if (!count)
        {
            if (timeout_clock)
                timeout_clock->time = operation.deadline;
            return terminal;
        }
        std::copy_n(_samples.data() + cursor, count, output.samples.begin());
        cursor += count;
        return {Flow::Data, count / _format.channels};
    }

    size_t chunk_frames = 32;
    size_t cursor = 0;
    bool stall_every_read = false;
    TestClock *timeout_clock = nullptr;
    Transfer terminal{Flow::End, 0, Error::None, EndEvidence::LengthSatisfied,
                      MediaIntegrity::FramingComplete};

private:
    Format _format;
    std::span<const int16_t> _samples;
    bool _waiting = false;
};

struct Drain
{
    std::vector<int16_t> samples;
    Transfer terminal{Flow::Failure, 0, Error::Timeout};
    size_t stalls = 0;
};

Drain convert(ScriptedPCM &producer, Format input, Format output, ChannelMap channels,
              size_t block_frames)
{
    detail::PCMConverter converter;
    REQUIRE(converter.configure(input, output, channels) == Error::None);
    TestClock clock;
    const Clock &active_clock = producer.timeout_clock ? *producer.timeout_clock : clock;
    const std::atomic<bool> cancel{false};
    std::vector<int16_t> block(block_frames * output.channels);
    Drain drained;
    for (size_t step = 0; step < 10000; ++step)
    {
        const Operation operation{active_clock, cancel, active_clock.now() + 50};
        const auto result = converter.read(producer, {output, block}, operation);
        if (result.flow == Flow::Data)
        {
            REQUIRE(result.count <= block_frames);
            drained.samples.insert(drained.samples.end(), block.begin(),
                                   block.begin() + result.count * output.channels);
        }
        else if (result.flow == Flow::WouldBlock)
            ++drained.stalls;
        else
        {
            drained.terminal = result;
            break;
        }
    }
    return drained;
}

TEST_CASE("upsampling interpolates across blocks and holds only the last input interval")
{
    const std::array<int16_t, 3> samples{0, 1000, 2000};
    ScriptedPCM producer({16000, 1}, samples);
    producer.chunk_frames = 1;
    producer.stall_every_read = true;
    const auto result = convert(producer, {16000, 1}, {32000, 2}, ChannelMap::DuplicateMono, 3);
    CHECK(result.samples == std::vector<int16_t>{0, 0, 500, 500, 1000, 1000, 1500, 1500,
                                                 2000, 2000, 2000, 2000});
    CHECK(result.stalls > 0);
    CHECK(result.terminal.flow == Flow::End);
    CHECK(result.terminal.integrity == MediaIntegrity::FramingComplete);
    CHECK(result.terminal.evidence == EndEvidence::LengthSatisfied);
}

TEST_CASE("downsampling preserves DC and flushes a clean partial interval")
{
    const std::array<int16_t, 8> samples{1234, -3000, 1234, -3000, 1234, -3000, 1234, -3000};
    ScriptedPCM producer({48000, 2}, samples);
    producer.chunk_frames = 1;
    producer.stall_every_read = true;
    const auto result = convert(producer, {48000, 2}, {16000, 1}, ChannelMap::Right, 2);
    CHECK(result.samples == std::vector<int16_t>{-3000, -3000});
    CHECK(result.stalls > 0);
    CHECK(result.terminal.flow == Flow::End);
}

TEST_CASE("fractional phase is independent of read boundaries")
{
    std::array<int16_t, 333> pcm;
    for (size_t index = 0; index < pcm.size(); ++index)
        pcm[index] = static_cast<int16_t>((static_cast<int>(index) % 13 - 6) * 3000);
    for (const uint32_t rate : {16000, 48000})
    {
        ScriptedPCM contiguous({44100, 1}, pcm);
        ScriptedPCM split({44100, 1}, pcm);
        split.chunk_frames = 3;
        split.stall_every_read = true;
        const auto full = convert(contiguous, {44100, 1}, {rate, 1}, ChannelMap::Preserve, 47);
        const auto partial = convert(split, {44100, 1}, {rate, 1}, ChannelMap::Preserve, 1);
        CHECK(full.samples.size() == (pcm.size() * rate + 44099) / 44100);
        CHECK(partial.samples == full.samples);
        CHECK(partial.terminal.flow == Flow::End);
    }
}

TEST_CASE("channel mapping is explicit and uses wide arithmetic")
{
    constexpr std::array<int16_t, 4> pcm{32767, 32767, -32768, -32767};
    ScriptedPCM stereo({48000, 2}, pcm);
    const auto averaged = convert(stereo, {48000, 2}, {48000, 1}, ChannelMap::AverageStereo, 2);
    CHECK(averaged.samples == std::vector<int16_t>{32767, -32767});

    ScriptedPCM automatic_stereo({48000, 2}, pcm);
    CHECK(convert(automatic_stereo, {48000, 2}, {48000, 1}, ChannelMap::Mono, 2).samples ==
          averaged.samples);
    ScriptedPCM automatic_mono({48000, 1}, pcm);
    CHECK(convert(automatic_mono, {48000, 1}, {48000, 1}, ChannelMap::Mono, 2).samples ==
          std::vector<int16_t>(pcm.begin(), pcm.end()));

    ScriptedPCM left({48000, 2}, pcm);
    const auto selected = convert(left, {48000, 2}, {48000, 1}, ChannelMap::Left, 2);
    CHECK(selected.samples == std::vector<int16_t>{32767, -32768});

    detail::PCMConverter converter;
    CHECK(converter.configure({48000, 2}, {48000, 1}, ChannelMap::Preserve) == Error::Unsupported);
    CHECK(converter.configure({48000, 2}, {48000, 2}, ChannelMap::DuplicateMono) ==
          Error::Unsupported);
    CHECK(converter.configure({48000, 1}, {192001, 1}, ChannelMap::Preserve) == Error::Unsupported);
}

TEST_CASE("rate-matched channel mapping preserves cached samples and the terminal failure")
{
    constexpr Format input{44100, 2};
    constexpr Format output{44100, 1};
    constexpr std::array<int16_t, 10> samples{
        -32768, 32767, 700, 200, -1000, 100, 3000, 1000, -1200, -800};
    ScriptedPCM producer(input, samples);
    producer.chunk_frames = 3;
    producer.stall_every_read = true;
    producer.terminal = {Flow::Failure, 0, Error::Source};
    const auto result = convert(producer, input, output, ChannelMap::AverageStereo, 2);
    CHECK(result.samples == std::vector<int16_t>{0, 450, -450, 2000, -1000});
    CHECK(result.stalls > 0);
    CHECK(result.terminal.error == Error::Source);
}

TEST_CASE("conversion retains complete output before an error and honors cancellation")
{
    constexpr std::array<int16_t, 4> pcm{1200, 1200, 1200, 2000};
    ScriptedPCM producer({48000, 1}, pcm);
    producer.terminal = {Flow::Failure, 0, Error::Source};
    const auto result = convert(producer, {48000, 1}, {16000, 1}, ChannelMap::Preserve, 10);
    CHECK(result.samples == std::vector<int16_t>{1200});
    CHECK(result.terminal.error == Error::Source);

    detail::PCMConverter converter;
    REQUIRE(converter.configure({48000, 1}, {96000, 1}, ChannelMap::Preserve) == Error::None);
    ScriptedPCM staged({48000, 1}, pcm);
    TestClock clock;
    std::atomic<bool> cancel{false};
    const Operation operation{clock, cancel, 50};
    std::array<int16_t, 1> frame;
    CHECK(converter.read(staged, {{96000, 1}, frame}, operation).flow == Flow::Data);
    cancel.store(true);
    CHECK(converter.read(staged, {{96000, 1}, frame}, operation).flow == Flow::Cancelled);
    cancel.store(false);
    clock.time = operation.deadline;
    CHECK(converter.read(staged, {{96000, 1}, frame}, operation).error == Error::Timeout);
}

TEST_CASE("failed pulls follow completed conversion intervals across input and output boundaries")
{
    constexpr std::array<int16_t, 7> pcm{2700, 2700, 2700, 2700, 2700, 2700, 2700};
    for (const size_t block : {1, 2, 9})
    {
        for (const size_t chunk : {1, 4, 32})
        {
            for (const auto error : {Error::Timeout, Error::Source})
            {
                CAPTURE(block);
                CAPTURE(chunk);
                CAPTURE(static_cast<int>(error));
                TestClock clock;
                ScriptedPCM producer({48000, 1}, pcm);
                producer.chunk_frames = chunk;
                producer.terminal = error == Error::Timeout ? Transfer{Flow::WouldBlock}
                                                          : Transfer{Flow::Failure, 0, error};
                if (error == Error::Timeout)
                    producer.timeout_clock = &clock;
                const auto result = convert(producer, {48000, 1}, {16000, 1},
                                            ChannelMap::Preserve, block);
                CHECK(result.samples == std::vector<int16_t>{2700, 2700});
                CHECK(result.terminal.flow == Flow::Failure);
                CHECK(result.terminal.error == error);
            }
        }
    }
}

TEST_CASE("reconfiguring the downsampler clears its filter and terminal state")
{
    constexpr Format input{48000, 2};
    constexpr Format output{16000, 2};
    constexpr std::array<int16_t, 8> old_pcm{500, -1000, 900, -1200, 1500, -900, 2000, -700};
    constexpr std::array<int16_t, 6> new_pcm{-4000, 3000, -4000, 3000, -4000, 3000};
    TestClock clock;
    const std::atomic<bool> cancel{false};
    const Operation operation{clock, cancel, 50};
    ScriptedPCM original(input, old_pcm);
    original.terminal = {Flow::Failure, 0, Error::Source};
    detail::PCMConverter converter;
    REQUIRE(converter.configure(input, output, ChannelMap::Preserve) == Error::None);
    std::array<int16_t, 4> block{};
    CHECK(converter.read(original, {output, block}, operation).count == 1);
    CHECK(converter.read(original, {output, block}, operation).error == Error::Source);
    REQUIRE(converter.configure(input, output, ChannelMap::Preserve) == Error::None);
    ScriptedPCM restarted(input, new_pcm);
    CHECK(converter.read(restarted, {output, block}, operation).count == 1);
    CHECK(block[0] == -4000);
    CHECK(block[1] == 3000);
    CHECK(converter.read(restarted, {output, block}, operation).flow == Flow::End);
}

double tone_gain(Format input, Format output, uint32_t frequency)
{
    constexpr double amplitude = 24000;
    constexpr double turn = 2.0 * std::numbers::pi;
    std::vector<int16_t> signal(input.rate / 2);
    for (size_t index = 0; index < signal.size(); ++index)
        signal[index] = static_cast<int16_t>(
            std::round(amplitude * std::sin(turn * frequency * index / input.rate)));

    ScriptedPCM producer(input, signal);
    producer.chunk_frames = 17;
    const auto result = convert(producer, input, output, ChannelMap::Preserve, 53);
    REQUIRE(result.terminal.flow == Flow::End);
    REQUIRE(result.samples.size() == output.rate / 2);
    const auto settled = std::span(result.samples).subspan(output.rate / 8, output.rate / 4);
    const uint32_t alias = std::min(frequency % output.rate,
                                    output.rate - frequency % output.rate);
    double cosine = 0;
    double sine = 0;
    for (size_t index = 0; index < settled.size(); ++index)
    {
        const double angle = turn * alias * index / output.rate;
        cosine += settled[index] * std::cos(angle);
        sine += settled[index] * std::sin(angle);
    }
    return 20.0 * std::log10(2.0 * std::hypot(cosine, sine) / settled.size() / amplitude);
}

TEST_CASE("downsampling preserves the passband and rejects stopband aliases")
{
    constexpr std::array pairs{std::pair{48000U, 16000U}, std::pair{44100U, 16000U},
                               std::pair{44100U, 22050U}, std::pair{48000U, 19600U},
                               std::pair{48000U, 44100U}, std::pair{192000U, 8000U}};
    for (const auto &[input, output] : pairs)
    {
        CAPTURE(input);
        CAPTURE(output);
        const auto low = tone_gain({input, 1}, {output, 1}, 400);
        const auto edge = tone_gain({input, 1}, {output, 1}, output * 11 / 160 * 4);
        CAPTURE(low);
        CAPTURE(edge);
        CHECK(low == doctest::Approx(0.0).epsilon(0.15));
        CHECK(edge >= -2.2);
        CHECK(edge < 0.1);
        const auto stop_width = (input - output) / 2;
        for (const auto percent : {0, 1, 10, 25, 50, 90})
        {
            const auto frequency = (output / 2 + stop_width * percent / 100) / 4 * 4 + 4;
            CAPTURE(frequency);
            const auto gain = tone_gain({input, 1}, {output, 1}, frequency);
            CAPTURE(gain);
            CHECK(gain <= -40.0);
        }
    }
    const auto alias = tone_gain({48000, 1}, {16000, 1}, 9000);
    CHECK(alias <= -50.0);
}
} // namespace
