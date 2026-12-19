#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "../lib/audio-dac/ClassicDacSink.h"
#include "../lib/audio/AudioToneProducer.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <functional>
#include <random>
#include <thread>

namespace audio
{
struct ClassicDacTestAccess
{
    static void seed_pcm(ClassicDacSink &sink, uint64_t base)
    {
        const auto low = static_cast<uint32_t>(base);
        sink._accepted = base;
        sink._written = sink._read = sink._settled_end = low;
        sink._slot_written = sink._slot_read = low;
        sink._completed_end = low;
        std::fill_n(sink._loaded_end, ClassicDacSink::descriptors, low);
        sink._snapshot = UINT32_MAX - 3;
    }

    static void seed_eof(ClassicDacSink &sink)
    {
        sink._callbacks = UINT32_MAX - 1;
        sink._first_eof = 1;
        sink._saw_eof = true;
    }

    static void seed_publication_wrap(ClassicDacSink &sink)
    {
        sink._snapshot = UINT32_MAX - 1;
    }
};
}

namespace
{
using namespace audio;
constexpr Format mono{32000, 1};

class TestClock final : public Clock
{
public:
    Tick now() const noexcept override { return time; }
    Tick time = 1;
};

class TestDriver final : public ClassicDacDriver
{
public:
    Error start(ClassicDacSink &, uint32_t requested, uint32_t &effective) noexcept override
    {
        ++opens;
        effective = requested;
        return open_error;
    }
    Error stop() noexcept override
    {
        ++closes;
        if (during_stop)
            during_stop();
        return uncertain ? Error::Output : close_error;
    }
    bool reboot_required() const noexcept override { return uncertain; }
    void before_timed_commit() noexcept override
    {
        if (during_commit)
            during_commit();
    }
    unsigned opens = 0;
    unsigned closes = 0;
    Error open_error = Error::None;
    Error close_error = Error::None;
    bool uncertain = false;
    std::function<void()> during_stop;
    std::function<void()> during_commit;
};

struct Fixture
{
    TestClock clock;
    std::atomic<bool> cancel{false};
    Operation operation{clock, cancel, UINT64_MAX};
    TestDriver *driver = new TestDriver;
    ClassicDacSink sink{std::unique_ptr<ClassicDacDriver>(driver)};
    using Descriptor = std::array<uint16_t, ClassicDacSink::descriptor_frames>;
    std::array<Descriptor, ClassicDacSink::descriptors> descriptors{};
    size_t next = 0;
    size_t last = 0;
    Tick eof_time = 1;

    const Descriptor &dma() const { return descriptors[last]; }

    ~Fixture()
    {
        cancel = true;
        driver->close_error = Error::None;
        driver->uncertain = false;
        const auto closed = sink.close(operation);
        CHECK((closed == SinkClose::Quiet || closed == SinkClose::Discarded || closed == SinkClose::TimedOut));
    }
    void eof()
    {
        last = next;
        auto &buffer = descriptors[next];
        sink.refill(buffer.data(), buffer.size(), eof_time);
        eof_time += 4000;
        next = (next + 1) % descriptors.size();
    }
};

TEST_CASE("only supported mono formats acquire the DAC")
{
    Fixture test;
    CHECK(test.sink.open({16000, 1}, test.operation).error == Error::Unsupported);
    CHECK(test.sink.open({32000, 2}, test.operation).error == Error::Unsupported);
    CHECK(test.driver->opens == 0);
    CHECK(test.sink.open(mono, test.operation).format == mono);
    CHECK(test.sink.open(mono, test.operation).error == Error::Busy);
    CHECK(test.driver->opens == 1);
}

TEST_CASE("partial initialization cleans up and a failed release retains the claim")
{
    Fixture test;
    SUBCASE("driver initialization failure") { test.driver->open_error = Error::Output; }
    SUBCASE("driver DMA allocation failure") { test.driver->open_error = Error::Allocation; }
    CHECK(test.sink.open(mono, test.operation).error == test.driver->open_error);
    test.driver->close_error = Error::Output;
    CHECK(test.sink.close(test.operation) == SinkClose::Failure);
    CHECK(test.sink.open(mono, test.operation).error == Error::Busy);
    test.driver->close_error = Error::None;
    CHECK(test.sink.close(test.operation) == SinkClose::Quiet);
    CHECK(test.driver->closes == 2);
    test.driver->open_error = Error::None;
    CHECK(test.sink.open(mono, test.operation).error == Error::None);
}

TEST_CASE("signed PCM reaches every DAC endpoint and short tails drain at midpoint")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    const std::array<int16_t, 5> input{-32768, -1, 0, 1, 32767};
    CHECK(test.sink.write({mono, input}, test.operation).frames == input.size());
    for (size_t idx = 0; idx < ClassicDacSink::descriptors; ++idx)
        test.eof();
    CHECK(test.dma()[0] == 0x8000);
    CHECK(test.sink.stats().queued == input.size());
    CHECK(test.sink.close(test.operation) == SinkClose::Pending);
    test.eof();
    const std::array<uint16_t, 5> expected{0, 0x7f00, 0x8000, 0x8000, 0xff00};
    CHECK(std::equal(expected.begin(), expected.end(), test.dma().begin()));
    CHECK(test.dma()[5] == 0x8000);
    CHECK(test.sink.presentation().quality == PresentationQuality::Estimated);
    CHECK(test.sink.presentation().device_end == 5);
    CHECK(test.sink.presentation().presented_end == 0);
    for (size_t idx = 0; idx < ClassicDacSink::descriptors; ++idx)
    {
        test.eof();
        CHECK(test.sink.close(test.operation) == SinkClose::Pending);
        CHECK(test.sink.presentation().presented_end == 0);
        CHECK(std::ranges::all_of(test.dma(), [](auto sample) { return sample == 0x8000; }));
    }
    test.eof();
    CHECK(test.sink.presentation().presented_end == 5);
    CHECK(test.sink.presentation().time->earliest < test.sink.presentation().time->latest);
    CHECK(test.sink.close(test.operation) == SinkClose::Quiet);
}

TEST_CASE("starvation padding never advances the accepted PCM timeline")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    std::array<int16_t, ClassicDacSink::priming_frames> initial{};
    REQUIRE(test.sink.write({mono, initial}, test.operation).frames == initial.size());
    test.sink.observe_silence(Silence::Playback);
    for (size_t index = 0; index < 16; ++index)
        test.eof();
    REQUIRE(test.sink.presentation().presented_end == initial.size());
    const auto stable = test.sink.presentation();
    for (size_t index = 0; index < 16; ++index)
        test.eof();
    CHECK(test.sink.stats().padding[static_cast<size_t>(Silence::Playback)] > 0);
    CHECK(test.sink.presentation().presented_end == initial.size());
    CHECK(test.sink.presentation().time == stable.time);

    std::array<int16_t, 13> more{};
    REQUIRE(test.sink.write({mono, more}, test.operation).frames == more.size());
    test.eof();
    CHECK(test.sink.presentation().device_end == initial.size() + more.size());
    CHECK(test.sink.presentation().presented_end == initial.size());
    ++test.next;
    test.eof();
    CHECK(test.sink.fault() == Error::Output);
    CHECK(test.sink.presentation().presented_end == initial.size());
    CHECK(test.sink.close(test.operation) == SinkClose::Discarded);
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    CHECK(test.sink.presentation().device_end == 0);
    CHECK(test.sink.presentation().presented_end == 0);
}

TEST_CASE("uncertain SDK allocation retains exclusive ownership")
{
    Fixture test;
    SUBCASE("DAC handle allocation after registering the channel")
    {
        test.driver->uncertain = true;
    }
    SUBCASE("DMA state allocation after claiming I2S0")
    {
        test.driver->uncertain = true;
    }
    test.driver->open_error = Error::Allocation;
    CHECK(test.sink.open(mono, test.operation).error == Error::Allocation);
    CHECK(test.sink.stats().reboot_required);
    CHECK(test.sink.close(test.operation) == SinkClose::Failure);
    CHECK(test.sink.open(mono, test.operation).error == Error::Busy);
}

TEST_CASE("missed descriptor or ambiguous timing latches midpoint and discards the tail")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    std::array<int16_t, ClassicDacSink::queue_frames> input;
    input.fill(32767);
    CHECK(test.sink.write({mono, input}, test.operation).frames == input.size());
    for (size_t idx = 0; idx < ClassicDacSink::descriptors; ++idx)
        test.eof();
    CHECK(test.dma().front() == 0xff00);
    const auto queued = test.sink.stats().queued;
    DacFault expected = DacFault::Descriptor;
    SUBCASE("a descriptor address was skipped") { ++test.next; }
    SUBCASE("one or more rotations may have elapsed")
    {
        test.eof_time += Tick{1} << 32;
        expected = DacFault::Timing;
    }
    test.eof();
    CHECK(test.sink.fault() == Error::Output);
    CHECK(test.sink.stats().discontinuity == expected);
    if (expected == DacFault::Timing)
        CHECK(test.sink.stats().elapsed_us > UINT32_MAX);
    CHECK(std::ranges::all_of(test.dma(), [](auto sample) { return sample == 0x8000; }));
    CHECK(test.sink.stats().queued == queued);
    CHECK(test.sink.write({mono, input}, test.operation).kind == WriteKind::Failure);
    CHECK(test.sink.close(test.operation) == SinkClose::Discarded);
}

TEST_CASE("an oversized EOF event cannot write past the expected descriptor")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    std::array<uint16_t, ClassicDacSink::descriptor_frames + 1> buffer{};
    buffer.back() = 0x1234;
    CHECK(test.sink.refill(buffer.data(), buffer.size(), 1) == DacFault::Descriptor);
    CHECK(buffer.back() == 0x1234);
    CHECK(test.sink.presentation().presented_end == 0);
}

TEST_CASE("silence distinguishes startup, pause, playback starvation and tail")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    test.sink.observe_silence(Silence::Startup);
    for (size_t idx = 0; idx < ClassicDacSink::descriptors; ++idx)
        test.eof();
    test.sink.observe_silence(Silence::Paused);
    test.eof();
    std::array<int16_t, ClassicDacSink::priming_frames> pcm{};
    CHECK(test.sink.write({mono, pcm}, test.operation).frames == pcm.size());
    test.sink.observe_silence(Silence::Playback);
    for (size_t idx = 0; idx < ClassicDacSink::descriptors; ++idx)
        test.eof();
    test.eof();
    CHECK(test.sink.close(test.operation) == SinkClose::Pending);
    test.eof();
    const auto padding = test.sink.stats().padding;
    CHECK(padding[static_cast<size_t>(Silence::Startup)] == ClassicDacSink::priming_frames);
    CHECK(padding[static_cast<size_t>(Silence::Paused)] == ClassicDacSink::descriptor_frames);
    CHECK(padding[static_cast<size_t>(Silence::Playback)] == ClassicDacSink::descriptor_frames);
    CHECK(padding[static_cast<size_t>(Silence::Tail)] == ClassicDacSink::descriptor_frames);
}

TEST_CASE("concurrent producer and descriptor refill preserve the accepted PCM sequence")
{
    using namespace std::chrono_literals;
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    bool guarded = false;
    SUBCASE("ordinary producer") {}
    SUBCASE("guarded timed producer") { guarded = true; }
    constexpr size_t frames = 8192;
    std::array<int16_t, frames> input;
    for (size_t idx = 0; idx < input.size(); ++idx)
        input[idx] = idx % 2 ? 32767 : -32768;

    std::array<uint16_t, frames> output{};
    std::atomic<bool> done{false};
    std::atomic<bool> force_callback{false};
    std::atomic<bool> callback_done{false};
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    if (guarded)
        test.driver->during_commit = [&] {
            if (force_callback.exchange(true))
                return;
            while (!callback_done && std::chrono::steady_clock::now() < deadline)
                std::this_thread::yield();
        };
    size_t presented = 0;
    std::thread consumer([&] {
        while (!done && presented < frames)
        {
            const bool forced = force_callback.load();
            test.eof();
            if (forced)
                callback_done = true;
            for (const auto word : test.dma())
                if (word != 0x8000 && presented < frames)
                    output[presented++] = word;
            if (guarded)
                std::this_thread::sleep_for(25us);
            else
                std::this_thread::yield();
        }
        done = true;
    });
    size_t written = 0;
    while (written < frames && !done && std::chrono::steady_clock::now() < deadline)
    {
        const ConstPcmBuffer samples{mono, std::span(input).subspan(written)};
        const auto result = guarded ? test.sink.write_timed(samples, test.sink.output_clock(), test.operation)
                                    : test.sink.write(samples, test.operation);
        written += result.frames;
        std::this_thread::yield();
    }
    while (!done && std::chrono::steady_clock::now() < deadline)
        std::this_thread::yield();
    done = true;
    consumer.join();
    REQUIRE(written == frames);
    REQUIRE(presented == frames);
    if (guarded)
        CHECK(test.sink.stats().stale_offers > 0);
    for (size_t idx = 0; idx < frames; ++idx)
        REQUIRE(output[idx] == (idx % 2 ? 0xff00 : 0));
}

TEST_CASE("bounded writes accept only the available prefix through ring wrap")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    std::array<int16_t, ClassicDacSink::queue_frames + 5> input;
    input.fill(-32768);
    const auto written = test.sink.write({mono, input}, test.operation);
    CHECK(written.frames == ClassicDacSink::queue_frames);
    CHECK(written.kind == WriteKind::Progress);
    CHECK(test.sink.write({mono, input}, test.operation).kind == WriteKind::WouldBlock);
    for (size_t idx = 0; idx < ClassicDacSink::descriptors; ++idx)
        test.eof();
    CHECK(test.dma().back() == 0);
    const std::array<int16_t, 3> suffix{32767, 0, 32767};
    CHECK(test.sink.write({mono, suffix}, test.operation).frames == suffix.size());
    for (size_t idx = 0; idx < 7; ++idx)
        test.eof();
    test.eof();
    CHECK(test.dma()[0] == 0xff00);
    CHECK(test.dma()[1] == 0x8000);
    CHECK(test.dma()[2] == 0xff00);
    CHECK(test.dma().back() == 0x8000);
    CHECK(test.sink.stats().backpressure == 2);
    CHECK(test.sink.stats().peak_queued == ClassicDacSink::queue_frames);
}

TEST_CASE("shutdown can release stalled DMA and repeat without a stale sample")
{
    Fixture test;
    const std::array<int16_t, 1> sample{32767};
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    CHECK(test.sink.write({mono, sample}, test.operation).frames == 1);
    CHECK(test.sink.close(test.operation) == SinkClose::Pending);
    test.clock.time = test.operation.deadline;
    CHECK(test.sink.write({mono, sample}, test.operation).error == Error::Timeout);
    CHECK(test.sink.close(test.operation) == SinkClose::TimedOut);
    test.clock.time = 1;
    test.next = 0;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    test.eof();
    CHECK(test.dma().front() == 0x8000);
    test.cancel = true;
    CHECK(test.sink.write({mono, sample}, test.operation).error == Error::Closed);
    CHECK(test.sink.close(test.operation) == SinkClose::Quiet);
    CHECK(test.driver->closes == 2);
}

TEST_CASE("shared playback and shutdown deliver a short tone through the DMA seam")
{
    using namespace std::chrono_literals;
    auto sink = std::make_unique<ClassicDacSink>(std::make_unique<TestDriver>());
    auto *output = sink.get();
    const Tone tone{mono, 440, 12000, 20};
    const std::array adapters{tone_producer(tone)};
    const Config config{{1, {1, 0, 4096, 4096, 0, 8}}, {},
                        1000000, 1000000, 1000000, 1000000, mono, 128, 65536};
    auto clock = make_native_clock();
    const auto *time = clock.get();
    Domain domain(1, config, {{}, {}, adapters}, make_native_runtime(1),
                  std::move(clock), std::move(sink));
    REQUIRE(domain.initialization() == Error::None);
    Service service(domain);
    const auto admin = domain.authority();
    const auto client = domain.register_client(admin, LaneClass::Media).client;
    const auto admitted = service.play(client, {"tone"});
    CHECK(admitted.error == Error::None);
    std::array<Fixture::Descriptor, ClassicDacSink::descriptors> dma{};
    size_t audible_words = 0;
    Tick eof = 0;
    size_t descriptor = 0;
    const auto drive = [&] {
        domain.pump();
        if (output->stats().open)
        {
            const auto now = time->now();
            if (!eof)
                eof = now;
            if (now >= eof)
            {
                auto &buffer = dma[descriptor++ % dma.size()];
                output->refill(buffer.data(), buffer.size(), eof);
                audible_words += std::count_if(buffer.begin(), buffer.end(),
                                               [](auto sample) { return sample != 0x8000; });
                eof += 4000;
            }
        }
        std::this_thread::yield();
    };
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    do
        drive();
    while ((domain.usage().media.sessions || output->stats().open) &&
           std::chrono::steady_clock::now() < deadline);
    CHECK(audible_words > 0);
    CHECK(domain.route_status().accepted_frames == 20);
    CHECK(domain.route_status().presentation.presented_end == 20);
    CHECK(service.status(admitted.key, client).status.terminal == Terminal::Completed);
    const auto fence = service.fence(admitted.key, client);
    REQUIRE(fence.has_value());
    CHECK(service.poll(*fence, client, FenceRequirement::AllowEstimate) == FenceResult::Presented);
    CHECK(domain.request_shutdown(admin) == Error::None);
    const auto shutdown_deadline = std::chrono::steady_clock::now() + 2s;
    do
        drive();
    while (domain.shutdown() != Shutdown::Complete &&
           std::chrono::steady_clock::now() < shutdown_deadline);
    CHECK(domain.shutdown() == Shutdown::Complete);
}
TEST_CASE("frame, snapshot and timestamp low words wrap through a real refill")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    constexpr uint64_t base = (uint64_t{1} << 32) - 64;
    ClassicDacTestAccess::seed_pcm(test.sink, base);
    test.eof_time = (Tick{1} << 32) - 18000;
    const std::array<int16_t, 200> samples{};
    REQUIRE(test.sink.write({mono, samples}, test.operation).frames == samples.size());
    test.sink.prime_tail();
    for (size_t index = 0; index < 4; ++index)
        test.eof();
    auto position = test.sink.presentation();
    CHECK(position.device_end == base + 128);
    CHECK(position.presented_end == base);
    for (size_t index = 0; index < 4; ++index)
        test.eof();
    position = test.sink.presentation();
    CHECK(position.device_end == base + samples.size());
    CHECK(position.presented_end == base);
    test.eof();
    position = test.sink.presentation();
    CHECK(position.presented_end == base + 128);
    CHECK(position.time->earliest == (Tick{1} << 32));
    CHECK(position.time->latest > position.time->earliest);
    test.eof();
    CHECK(test.sink.presentation().presented_end == base + samples.size());
    CHECK(test.sink.close(test.operation) == SinkClose::Quiet);
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    CHECK_FALSE(test.sink.presentation().time);
    CHECK(test.sink.presentation().device_end == 0);
    CHECK(test.sink.presentation().presented_end == 0);
    CHECK(test.sink.stats().completions == 0);
    CHECK(test.sink.stats().elapsed_us == 0);
}

TEST_CASE("EOF diagnostic elapsed time survives callback count rollover")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    ClassicDacTestAccess::seed_eof(test.sink);
    test.eof_time = (Tick{1} << 32) + 1;
    test.eof();
    const auto previous = test.sink.stats().elapsed_us;
    REQUIRE(previous == (Tick{1} << 32));
    test.eof();
    test.eof();
    CHECK(test.sink.stats().elapsed_us == previous + 8000);
    CHECK(test.sink.stats().completions == (uint64_t{1} << 32) + 1);
}

TEST_CASE("Classic DAC has no presentation progress when startup is capped at 64 frames")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    const std::array<int16_t, 64> samples{};
    REQUIRE(test.sink.write({mono, samples}, test.operation).frames == samples.size());
    for (size_t index = 0; index < 20; ++index)
        test.eof();
    CHECK(test.sink.stats().queued == samples.size());
    CHECK(test.sink.presentation().device_end == 0);
    CHECK(test.sink.presentation().presented_end == 0);
    test.sink.prime_tail();
    for (size_t index = 0; index < 6; ++index)
        test.eof();
    CHECK(test.sink.presentation().presented_end == samples.size());
}

TEST_CASE("Classic reports drain deadline separately from presentation and driver release")
{
    Fixture test;
    Tick deadline = 32002;
    auto expected = SinkClose::Quiet;
    SUBCASE("timely tail observed later") {}
    SUBCASE("tail exactly at the deadline") { deadline = 32001; }
    SUBCASE("time window crosses the deadline")
    {
        deadline = 30000;
        expected = SinkClose::TimedOut;
    }
    SUBCASE("tail after the deadline")
    {
        deadline = 16000;
        expected = SinkClose::TimedOut;
    }
    const Operation drain{test.clock, test.cancel, deadline};
    REQUIRE(test.sink.open(mono, drain).error == Error::None);
    const std::array<int16_t, 64> samples{};
    REQUIRE(test.sink.write({mono, samples}, drain).frames == samples.size());
    REQUIRE(test.sink.close(drain) == SinkClose::Pending);
    for (size_t index = 0; index < 9; ++index)
    {
        test.clock.time = test.eof_time;
        test.eof();
    }
    REQUIRE(test.sink.presentation().presented_end == samples.size());
    REQUIRE(test.sink.presentation().time->latest == 32001);
    test.clock.time = 40000;
    CHECK(test.sink.close(drain) == expected);
    CHECK(test.driver->closes == 1);
    CHECK(test.sink.presentation().presented_end == samples.size());
}

TEST_CASE("Classic close credits evidence through the stop boundary")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    const std::array<int16_t, 64> samples{};
    REQUIRE(test.sink.write({mono, samples}, test.operation).frames == samples.size());
    REQUIRE(test.sink.close(test.operation) == SinkClose::Pending);
    for (size_t index = 0; index < 8; ++index)
        test.eof();
    REQUIRE(test.sink.presentation().presented_end == 0);
    test.cancel = true;
    test.clock.time = test.eof_time;
    auto expected = SinkClose::Quiet;
    SUBCASE("the final observation is at the cutoff") {}
    SUBCASE("the final observation is after the cutoff")
    {
        --test.clock.time;
        expected = SinkClose::Discarded;
    }
    test.driver->during_stop = [&test] { test.eof(); };
    CHECK(test.sink.close(test.operation) == expected);
    CHECK(test.sink.presentation().presented_end == (expected == SinkClose::Quiet ? samples.size() : 0));
}

TEST_CASE("timed DAC slots survive starvation and scheduled silence without earning PCM credit")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    CHECK(test.sink.output_clock().quality == PresentationQuality::Unknown);
    for (size_t i = 0; i < 4; ++i)
        test.eof();
    auto offer = test.sink.output_clock();
    REQUIRE(offer.quality == PresentationQuality::Estimated);
    CHECK(offer.elapsed_frames == 512);
    CHECK(offer.next_frame == 1024);
    CHECK(offer.next_time.earliest < offer.next_time.latest);
    offer.padding = 3;
    const std::array<int16_t, 3> pcm{-32768, 1, 32767};
    REQUIRE(test.sink.write_timed({mono, pcm}, offer, test.operation).frames == 3);
    const auto appended = test.sink.output_clock();
    CHECK(appended.next_frame == offer.next_frame + 6);
    CHECK(test.sink.stats().first_timed_slot == 1027);
    CHECK(test.sink.stats().accepted == 3);
    test.eof();
    CHECK(test.sink.presentation().device_end == 3);
    CHECK(test.sink.presentation().presented_end == 0);
    CHECK(test.dma()[0] == 0x8000);
    CHECK(test.dma()[2] == 0x8000);
    CHECK(test.dma()[3] == 0);
    CHECK(test.dma()[5] == 0xff00);
    CHECK(test.sink.stats().digital_first_slot == 1027);
    CHECK(test.sink.stats().timed_padding == 3);
    for (size_t i = 0; i < 6; ++i)
        test.eof();
    CHECK(test.sink.presentation().presented_end == 3);
    CHECK(test.sink.output_clock().elapsed_frames == 11 * 128);
}

TEST_CASE("guarded DAC writes settle only the committed prefix and reject stale incarnations")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    for (size_t i = 0; i < 4; ++i)
        test.eof();
    auto offer = test.sink.output_clock();
    const auto stale = offer;
    test.eof();
    const std::array<int16_t, 20> pcm{};
    CHECK(test.sink.write_timed({mono, pcm}, stale, test.operation).kind == WriteKind::WouldBlock);
    CHECK(test.sink.stats().accepted == 0);
    offer = test.sink.output_clock();
    offer.padding = ClassicDacSink::queue_frames - 2;
    const auto partial = test.sink.write_timed({mono, pcm}, offer, test.operation);
    CHECK(partial.frames == 2);
    CHECK(test.sink.stats().queued == ClassicDacSink::queue_frames);
    CHECK(test.sink.stats().accepted == 2);
    test.cancel = true;
    CHECK(test.sink.close(test.operation) == SinkClose::Discarded);
    test.cancel = false;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    for (size_t i = 0; i < 4; ++i)
        test.eof();
    CHECK(test.sink.write_timed({mono, pcm}, stale, test.operation).kind == WriteKind::WouldBlock);
    CHECK(test.sink.stats().accepted == 0);
}

TEST_CASE("the stale probe requires a DMA revision change and a real guard rejection")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    for (size_t i = 0; i < 4; ++i)
        test.eof();
    const std::array<int16_t, 2> pcm{100, 200};
    const auto offer = test.sink.output_clock();
    test.sink.probe_next_timed_offer();

    SUBCASE("no callback leaves the probe unverified")
    {
        CHECK(test.sink.write_timed({mono, pcm}, offer, test.operation).frames == 1);
        CHECK(test.sink.stats().stale_probe == StaleProbe::Unverified);
        CHECK(test.sink.stats().stale_offers == 0);
    }
    SUBCASE("an intervening callback rejects the offer and the fresh retry submits once")
    {
        test.driver->during_commit = [&] { test.eof(); };
        const auto rejected = test.sink.write_timed({mono, pcm}, offer, test.operation);
        test.driver->during_commit = {};
        CHECK(rejected.kind == WriteKind::WouldBlock);
        CHECK(rejected.frames == 0);
        CHECK(test.sink.stats().stale_probe == StaleProbe::Rejected);
        CHECK(test.sink.stats().accepted == 0);
        const auto fresh = test.sink.output_clock();
        CHECK(test.sink.write_timed({mono, pcm}, fresh, test.operation).frames == 2);
        CHECK(test.sink.stats().accepted == 2);
        CHECK(test.sink.stats().stale_probe == StaleProbe::Rejected);
        const auto evidence = test.sink.stats().stale_evidence;
        CHECK(evidence.offered_revision == offer.revision);
        CHECK(evidence.guard_revision == fresh.revision);
        CHECK(evidence.offered_slot == offer.next_frame);
        CHECK(evidence.rejected_frames == 0);
        CHECK(evidence.retry_revision == fresh.revision);
        CHECK(evidence.retry_slot == fresh.next_frame);
        CHECK(evidence.retry_frames == 2);
        CHECK(evidence.matching_retry_frames == evidence.offered_frames);
    }
    SUBCASE("an already stale offer cannot verify the injection")
    {
        test.eof();
        CHECK(test.sink.write_timed({mono, pcm}, offer, test.operation).frames == 0);
        CHECK(test.sink.stats().stale_probe == StaleProbe::Armed);
    }
}

TEST_CASE("guarded compatible prefix advances the DAC without recording a timed span")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    for (size_t i = 0; i < 4; ++i)
        test.eof();
    auto prefix = test.sink.output_clock();
    prefix.compatible_prefix = true;
    const std::array<int16_t, 2> pcm{100, 200};
    REQUIRE(test.sink.write_timed({mono, pcm}, prefix, test.operation).frames == pcm.size());
    CHECK(test.sink.stats().accepted == pcm.size());
    CHECK(test.sink.stats().timed_frames == 0);
    CHECK(test.sink.stats().first_timed_slot == 0);

    const auto timed = test.sink.output_clock();
    CHECK(timed.next_frame == prefix.next_frame + pcm.size());
    REQUIRE(test.sink.write_timed({mono, pcm}, timed, test.operation).frames == pcm.size());
    CHECK(test.sink.stats().timed_frames == pcm.size());
    CHECK(test.sink.stats().first_timed_slot == timed.next_frame);
}

TEST_CASE("physical slot identity survives EOF counter rollover")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    ClassicDacTestAccess::seed_eof(test.sink);
    test.eof_time = (Tick{1} << 32) - 4000;
    test.eof();
    const auto before = test.sink.output_clock();
    test.eof();
    const auto after = test.sink.output_clock();
    REQUIRE(before.quality == PresentationQuality::Estimated);
    REQUIRE(after.quality == PresentationQuality::Estimated);
    CHECK(after.elapsed_frames == before.elapsed_frames + 128);
    CHECK(after.next_frame == before.next_frame + 128);
    CHECK(after.next_time.earliest > before.next_time.earliest);
    CHECK(after.elapsed_frames == (uint64_t{1} << 32) * 128);
}

TEST_CASE("publication rollover rejects the stale slot and preserves cancellation of a staged prefix")
{
    Fixture test;
    REQUIRE(test.sink.open(mono, test.operation).error == Error::None);
    for (size_t idx = 0; idx < 4; ++idx)
        test.eof();
    ClassicDacTestAccess::seed_publication_wrap(test.sink);
    auto stale = test.sink.output_clock();
    stale.compatible_prefix = true;
    constexpr std::array<int16_t, 17> pcm{-32768, 32767};
    test.driver->during_commit = [&] { test.eof(); };
    CHECK(test.sink.write_timed({mono, pcm}, stale, test.operation).frames == 0);
    CHECK(test.sink.stats().accepted == 0);
    auto current = test.sink.output_clock();
    REQUIRE(current.revision < stale.revision);
    CHECK(current.next_frame == stale.next_frame + ClassicDacSink::descriptor_frames);
    test.driver->during_commit = [&] { test.cancel = true; };
    CHECK(test.sink.write_timed({mono, pcm}, current, test.operation).frames == 0);
    CHECK(test.sink.stats().queued == 0);
    test.cancel = false;
    test.driver->during_commit = {};
    CHECK(test.sink.write_timed({mono, pcm}, current, test.operation).frames == pcm.size());
    CHECK(test.sink.stats().accepted == pcm.size());
}

TEST_CASE("virtual Classic DMA rotates physical PCM through adversarial guarded writes")
{
    constexpr size_t descriptor_frames = 128;
    constexpr size_t descriptor_count = 4;
    constexpr size_t ring_frames = 1024;
    constexpr uint32_t first_seed = 0x2a1000;
    constexpr unsigned cycles = 3072;
    constexpr unsigned callbacks_per_cycle = 512;
    size_t stale_writes = 0;
    size_t partial_writes = 0;
    size_t full_writes = 0;

    const auto configured_seed = std::getenv("FUJINET_DAC_TEST_SEED");
    auto begin_seed = first_seed;
    auto end_seed = first_seed + cycles;
    if (configured_seed)
    {
        char *end = nullptr;
        const auto selected = std::strtoul(configured_seed, &end, 0);
        REQUIRE(end != configured_seed);
        REQUIRE(*end == '\0');
        REQUIRE(selected >= first_seed);
        REQUIRE(selected < first_seed + cycles);
        begin_seed = selected;
        end_seed = selected + 1;
    }
    for (uint32_t seed = begin_seed; seed < end_seed; ++seed)
    {
        CAPTURE(seed);
        std::mt19937 random(seed);
        Fixture test;
        const Format format{seed % 2 ? 44100U : 32000U, 1};
        const Tick origin = 100000 + random() % 6500;
        test.clock.time = origin;
        REQUIRE(test.sink.open(format, test.operation).error == Error::None);

        // The SDK starts with four zero-filled DMA buffers. Samples already in
        // a descriptor become audible on its next turn through the rotation.
        auto expected_dma = test.descriptors;
        std::array<uint16_t, ring_frames> future{};
        std::array<int16_t, 257> pcm{};
        uint64_t played = 0;
        uint64_t software_head = 0;
        uint64_t software_tail = 0;
        uint64_t accepted = 0;
        Tick eof = origin + descriptor_frames * ticks_per_second / format.rate;
        const auto retire = [&] {
            const auto index = (played / descriptor_frames) % descriptor_count;
            if (test.descriptors[index] != expected_dma[index])
            {
                INFO("DMA retirement slot=" << played << " ring read=" << software_head
                     << " written=" << software_tail << " accepted=" << accepted << " at=" << eof);
                REQUIRE(test.descriptors[index] == expected_dma[index]);
            }
            auto &replacement = expected_dma[index];
            replacement.fill(0x8000);
            for (size_t idx = 0; idx < descriptor_frames && software_head < software_tail; ++idx)
                replacement[idx] = future[software_head++ % ring_frames];
            test.clock.time = eof;
            REQUIRE(test.sink.refill(test.descriptors[index].data(), descriptor_frames, eof) == DacFault::None);
            played += descriptor_frames;
            eof = origin + (played + descriptor_frames) * ticks_per_second / format.rate + random() % 281;
        };

        while (played < descriptor_count * descriptor_frames)
            retire();

        auto wake = test.clock.time + random() % 2000;
        while (played < callbacks_per_cycle * descriptor_frames)
        {
            if (eof <= wake)
            {
                retire();
                continue;
            }
            test.clock.time = wake;
            auto offer = test.sink.output_clock();
            const auto depth = software_tail - software_head;
            const auto append = played + descriptor_count * descriptor_frames + depth;
            const auto ideal = origin + append * ticks_per_second / format.rate;
            if (offer.quality != PresentationQuality::Estimated || offer.next_frame != append ||
                offer.contiguous != ring_frames - depth || offer.next_time.earliest > ideal ||
                ideal > offer.next_time.latest)
            {
                INFO("forecast slot=" << offer.next_frame << " expected=" << append << " depth=" << depth
                     << " wake=" << wake << " EOF=" << eof << " ideal=" << ideal);
                FAIL("DAC forecast disagrees with the descriptor timeline");
            }

            offer.compatible_prefix = random() % 5 == 0;
            offer.padding = offer.compatible_prefix ? 0 : random() % 9;
            const auto offered = 1 + random() % pcm.size();
            const auto available = ring_frames - depth;
            const auto expected = offer.padding < available
                ? std::min<uint64_t>(offered, available - offer.padding) : 0;
            const auto code = [&](size_t index) { return 1 + ((accepted + index) * 53 + seed) % 254; };
            for (size_t idx = 0; idx < offered; ++idx)
                pcm[idx] = static_cast<int16_t>(static_cast<int32_t>(code(idx) * 256) - 32768);

            const bool callback_in_guard = expected && eof - wake < 420 && random() % 3 != 0;
            if (callback_in_guard)
                test.driver->during_commit = retire;
            const auto written = test.sink.write_timed({format, {pcm.data(), offered}}, offer, test.operation);
            test.driver->during_commit = {};
            if (written.frames != (callback_in_guard ? 0 : expected) ||
                written.kind != (written.frames ? WriteKind::Progress : WriteKind::WouldBlock))
            {
                INFO("guard slot=" << append << " depth=" << depth << " wake=" << wake << " EOF=" << eof
                     << " injected=" << callback_in_guard << " expected=" << expected << " wrote=" << written.frames);
                FAIL("DAC commitment disagrees with the descriptor timeline");
            }
            if (written.frames)
            {
                for (size_t idx = 0; idx < offer.padding; ++idx)
                    future[software_tail++ % ring_frames] = 0x8000;
                for (size_t idx = 0; idx < written.frames; ++idx)
                    future[software_tail++ % ring_frames] = static_cast<uint16_t>(code(idx) * 256);
                accepted += written.frames;
                partial_writes += written.frames < offered;
            }
            stale_writes += callback_in_guard;
            full_writes += !available;
            // Most wakes resemble the nominal 2 ms timer path. Some are delayed
            // by as much as a 100 Hz tick, with phase changing at each wake.
            wake = test.clock.time + 1200 + random() % 1601;
            if (random() % 12 == 0)
                wake += random() % 10001;
        }

        while (software_head != software_tail)
            retire();
        for (size_t idx = 0; idx < descriptor_count + 1; ++idx)
            retire();
        CHECK(test.sink.stats().accepted == accepted);
        CHECK(test.sink.presentation().presented_end == accepted);
        CHECK(test.sink.close(test.operation) == SinkClose::Quiet);
    }
    if (!configured_seed)
    {
        CHECK(stale_writes > 1000);
        CHECK(partial_writes > 1000);
        CHECK(full_writes > 1000);
    }
}

} // namespace
