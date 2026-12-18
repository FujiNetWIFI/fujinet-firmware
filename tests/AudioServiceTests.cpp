#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "AudioService.h"
#include "AudioMixer.h"
#include "AudioPcmMemoryProducer.h"
#include "AudioTimed.h"
#include "../lib/audio-dac/ClassicDacSink.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <limits>
#include <new>
#include <thread>
#include <vector>

namespace
{
using namespace audio;
constexpr Format pcm{22050, 1};
constexpr Resources testing_budget{2, 2, 100, 200, 100, 100};

class ManualClock final : public Clock
{
public:
    Tick now() const noexcept override { return time; }
    Tick time = 1;
};

class ManualRuntime final : public Runtime
{
public:
    struct Lifecycle
    {
        size_t starts = 0;
        size_t control_releases = 0;
        size_t destructions = 0;
    };

    ~ManualRuntime() override
    {
        if (lifecycle)
            ++lifecycle->destructions;
    }

    Error start() noexcept override
    {
        if (lifecycle)
            ++lifecycle->starts;
        return start_error;
    }
    size_t standing_internal_bytes() const noexcept override { return sizeof(*this); }
    void *allocate_control(size_t bytes) noexcept override
    {
        return fail_alloc ? nullptr : ::operator new(bytes, std::nothrow);
    }
    bool external_control() const noexcept override { return split_control; }
    void *allocate_external_control(size_t bytes) noexcept override
    {
        return fail_external ? nullptr : ::operator new(bytes, std::nothrow);
    }
    void release_control(void *allocation) noexcept override
    {
        if (lifecycle)
            ++lifecycle->control_releases;
        ::operator delete(allocation);
    }
    size_t capacity() const noexcept override { return workers.size(); }
    WorkerProfile worker_profile(size_t index) const noexcept override { return profiles[index]; }
    int16_t *allocate_samples(size_t count) noexcept override
    {
        if (fail_alloc)
            return nullptr;
        auto *samples = new (std::nothrow) int16_t[count];
        if (samples)
        {
            ++allocations;
            largest_allocation = std::max(largest_allocation, count);
        }
        return samples;
    }
    void release_samples(int16_t *samples) noexcept override
    {
        REQUIRE(allocations > 0);
        --allocations;
        delete[] samples;
    }
    Error launch(size_t index, uint64_t invocation, Work &work) noexcept override
    {
        if (fail_launch)
            return Error::Worker;
        REQUIRE(workers[index] == nullptr);
        workers[index] = &work;
        invocations[index] = invocation;
        completion[index] = 0;
        ++launches;
        return Error::None;
    }
    void wake(size_t) noexcept override {}
    success_is_true reap(size_t index, uint64_t invocation) noexcept override
    {
        if (completion[index] != invocation || hold_reap)
        {
            if (after_missed_reap)
                after_missed_reap();
            RETURN_ERROR_AS_FALSE();
        }
        workers[index] = nullptr;
        completion[index] = 0;
        RETURN_SUCCESS_AS_TRUE();
    }
    void step(size_t index)
    {
        if (workers[index] && completion[index] != invocations[index] &&
            workers[index]->step() == Step::Done)
            completion[index] = invocations[index];
    }
    void step_all()
    {
        for (size_t index = 0; index < workers.size(); ++index)
            step(index);
    }

    std::array<Work *, 3> workers{};
    std::array<WorkerProfile, 3> profiles{};
    std::array<uint64_t, 3> invocations{};
    std::array<uint64_t, 3> completion{};
    size_t largest_allocation = 0;
    bool fail_alloc = false;
    bool split_control = false;
    bool fail_external = false;
    bool fail_launch = false;
    bool hold_reap = false;
    std::function<void()> after_missed_reap;
    Error start_error = Error::None;
    Lifecycle *lifecycle = nullptr;
    size_t allocations = 0;
    size_t launches = 0;
};

class FakeSink final : public Sink
{
public:
    SinkOpen open(Format requested, const Operation &operation) noexcept override
    {
        ++opens;
        observation = {quality};
        if (during_open)
            during_open();
        if (device)
            return device->open(requested, operation);
        return {open_error, override_format.value_or(requested)};
    }
    SinkWrite write(ConstPcmBuffer input, const Operation &operation) noexcept override
    {
        ++writes;
        if (during_write)
            during_write();
        const auto count = std::min(limit, input.samples.size() / input.format.channels);
        if (device)
            return device->write({input.format, input.samples.first(count * input.format.channels)},
                                 operation);
        if (count)
        {
            last_sample = input.samples[count * input.format.channels - 1];
            const auto prefix = input.samples.first(count * input.format.channels);
            samples.insert(samples.end(), prefix.begin(), prefix.end());
        }
        return {count,
                fail_write ? WriteKind::Failure
                           : (count ? WriteKind::Progress : WriteKind::WouldBlock),
                fail_write ? Error::Output : Error::None};
    }
    SinkPresentation presentation() noexcept override
    {
        auto captured = device ? device->presentation() : observation;
        if (!device)
            captured.error = fault_error;
        if (after_observation)
            after_observation();
        return captured;
    }
    Error fault() const noexcept override { return device ? device->fault() : fault_error; }
    bool supports_timed_output() const noexcept override
    {
        return device ? device->supports_timed_output() : timed_output;
    }
    bool accepts_timed_format(Format native, Format output) const noexcept override
    {
        return device ? device->accepts_timed_format(native, output) : timed_format_allowed;
    }
    bool supports_timed_speech() const noexcept override
    {
        return !device || device->supports_timed_speech();
    }
    OutputClock output_clock() noexcept override
    {
        return device ? device->output_clock() : physical;
    }
    SinkWrite write_timed(ConstPcmBuffer input, const OutputClock &offer,
                          const Operation &operation) noexcept override
    {
        ++timed_writes;
        if (device)
        {
            if (before_timed_write)
                before_timed_write(offer);
            const auto count = std::min(limit, input.samples.size() / input.format.channels);
            if (!count)
                return {0, WriteKind::WouldBlock};
            return device->write_timed({input.format, input.samples.first(count * input.format.channels)},
                                       offer, operation);
        }
        if (stale_offer || offer.next_frame != physical.next_frame)
            return {0, WriteKind::WouldBlock};
        auto result = write(input, operation);
        physical.next_frame += result.frames;
        const auto elapsed = result.frames * ticks_per_second / input.format.rate;
        physical.next_time.earliest += elapsed;
        physical.next_time.latest += elapsed;
        return result;
    }
    void prime_tail() noexcept override
    {
        ++primes;
        if (device)
            device->prime_tail();
    }
    SinkClose close(const Operation &operation) noexcept override
    {
        ++closes;
        if (during_close)
            during_close();
        if (device)
            return device->close(operation);
        if (operation.cancelled() && immediate_discard)
            return SinkClose::Discarded;
        return close_result;
    }

    Error open_error = Error::None;
    bool timed_output = false;
    bool timed_format_allowed = true;
    bool stale_offer = false;
    size_t timed_writes = 0;
    OutputClock physical;
    std::unique_ptr<Sink> device;
    Error fault_error = Error::None;
    PresentationQuality quality = PresentationQuality::Unknown;
    SinkPresentation observation;
    size_t primes = 0;
    size_t limit = std::numeric_limits<size_t>::max();
    bool fail_write = false;
    bool immediate_discard = true;
    SinkClose close_result = SinkClose::Quiet;
    std::optional<Format> override_format;
    std::function<void()> during_open;
    std::function<void()> during_write;
    std::function<void(const OutputClock &)> before_timed_write;
    std::function<void()> after_observation;
    std::function<void()> during_close;
    size_t opens = 0;
    size_t closes = 0;
    size_t writes = 0;
    int16_t last_sample = 0;
    std::vector<int16_t> samples;
};

struct Trace
{
    std::array<char, 32> destruction{};
    size_t size = 0;
    size_t reads = 0;
    size_t source_opens = 0;
    bool source_opened = false;
    ManualClock *clock = nullptr;
    std::function<void()> on_conversion_failure;

    void record(char component)
    {
        REQUIRE(size < destruction.size());
        destruction[size++] = component;
    }
};

thread_local Trace *trace = nullptr;

class ScriptedSource final : public ByteSource
{
public:
    ~ScriptedSource() override { trace->record('s'); }
    Error open(std::string_view locator, const Operation &) noexcept override
    {
        _locator = locator;
        trace->source_opened = true;
        ++trace->source_opens;
        return (_locator == "fake:open-failure" ||
                (_locator == "fake:reopen-failure" && trace->source_opens > 1))
            ? Error::Open : Error::None;
    }
    SourceInfo info() const noexcept override { return {SeekCapability::Sequential, {}}; }
    Transfer read(std::span<uint8_t> bytes, const Operation &operation) noexcept override
    {
        ++trace->reads;
        if (operation.cancelled())
            return {Flow::Cancelled, 0, Error::None, {}};
        if (_locator == "fake:source-failure" || _locator == "fake:masked-failure")
            return {Flow::Failure, 0, Error::Truncated, {}};
        if (_locator.starts_with("fake:convert"))
        {
            if (!_data)
            {
                _data = true;
                std::fill_n(bytes.begin(), 3, uint8_t{7});
                return {Flow::Data, 3};
            }
            if (trace->on_conversion_failure)
                trace->on_conversion_failure();
            if (_locator == "fake:convert-timeout")
            {
                trace->clock->time = operation.deadline;
                return {Flow::WouldBlock};
            }
            return {Flow::Failure, 0, Error::Truncated};
        }
        if (_locator == "fake:starve" || (_locator == "fake:recover" && _step++ == 0))
            return {Flow::WouldBlock, 0, Error::None, {}};
        if (_data)
            return {Flow::End, 0, Error::None,
                    _locator == "fake:ambiguous" ? EndEvidence::CloseDelimited
                                                 : EndEvidence::FramingComplete};
        bytes.front() = 7;
        _data = true;
        return {Flow::Data, 1, Error::None, {}};
    }

private:
    std::string_view _locator;
    bool _data = false;
    int _step = 0;
};

class FakeDecoder final : public Decoder
{
public:
    ~FakeDecoder() override { trace->record('d'); }
    void bind(ByteSource &source) noexcept override { _source = &source; }
    ProducerOpen open(std::string_view locator, const Operation &) noexcept override
    {
        _mask_source_failure = locator == "fake:masked-failure";
        const Format native = locator.starts_with("fake:convert") ? Format{44100, 1} : pcm;
        return {locator == "fake:decoder-failure" ? Error::Decode : Error::None, native, {},
                ProducerStart::Ready, locator == "fake:reopen-failure"
                    ? SeekCapability::RandomAccess : SeekCapability::Sequential};
    }
    Transfer read(PcmBuffer output, const Operation &operation) noexcept override
    {
        std::array<uint8_t, 4> bytes{};
        auto result = _source->read(bytes, operation);
        if (_mask_source_failure && result.flow == Flow::Failure)
            return {Flow::End, 0, Error::None, EndEvidence::CloseDelimited};
        if (result.flow == Flow::Data)
            std::copy_n(bytes.begin(), result.count, output.samples.begin());
        return result;
    }

private:
    ByteSource *_source = nullptr;
    bool _mask_source_failure = false;
};

class Generated final : public PcmProducer
{
public:
    ProducerOpen open(std::string_view locator, const Operation &) noexcept override
    {
        _value = locator == "second" ? 21 : 11;
        _finite = locator == "finite";
        return {Error::None, pcm, {}};
    }
    Transfer read(PcmBuffer output, const Operation &) noexcept override
    {
        if (_finite && _produced)
            return {Flow::End, 0, Error::None, {}};
        _produced = true;
        std::fill(output.samples.begin(), output.samples.end(), _value);
        return {Flow::Data, output.samples.size(), Error::None, {}};
    }

private:
    int16_t _value = 0;
    bool _finite = false;
    bool _produced = false;
};

const std::array sources{SourceAdapter{
    "fake", {0, 0, 4, 5, 0, 0}, [](const void *) noexcept -> std::unique_ptr<ByteSource> {
        return std::unique_ptr<ByteSource>(new (std::nothrow) ScriptedSource());
    }}};
const std::array codecs{
    CodecAdapter{{0, 1, 6, 5, 0, 0},
                 [](const void *) noexcept -> std::unique_ptr<Decoder> {
                     return std::unique_ptr<Decoder>(new (std::nothrow) FakeDecoder());
                 }},
    CodecAdapter{{0, 1, 6, 5, 0, 0},
                 [](const void *) noexcept -> std::unique_ptr<Decoder> { return {}; }}};
const auto make_generated = [](const void *) noexcept -> std::unique_ptr<PcmProducer> {
    return std::unique_ptr<PcmProducer>(new (std::nothrow) Generated());
};
const std::array producers{
    ProducerAdapter{{0, 0, 10, 10, 0, 1}, make_generated},
    ProducerAdapter{{0, 0, 25, 15, 5, 2}, make_generated},
    ProducerAdapter{{0, 0, 100, 0, 0, 1}, make_generated},
    ProducerAdapter{{},
                    [](const void *) noexcept -> std::unique_ptr<PcmProducer> { return {}; }}};

struct ChunkedInput
{
    Format format;
    std::span<const int16_t> samples;
    size_t chunk;
    size_t available;
};

class ChunkedProducer final : public PcmProducer
{
public:
    explicit ChunkedProducer(const ChunkedInput &input) : _input(input) {}
    ProducerOpen open(std::string_view, const Operation &) noexcept override
    {
        return {Error::None, _input.format, {}};
    }
    Transfer read(PcmBuffer buffer, const Operation &) noexcept override
    {
        if (_cursor == _input.samples.size())
            return {Flow::End};
        const auto count = std::min({buffer.samples.size(), _input.available - _cursor,
                                     _input.chunk});
        if (!count)
            return {Flow::WouldBlock};
        std::copy_n(_input.samples.begin() + _cursor, count, buffer.samples.begin());
        _cursor += count;
        return {Flow::Data, count};
    }

private:
    const ChunkedInput &_input;
    size_t _cursor = 0;
};

ProducerAdapter chunked_pcm(const ChunkedInput &input)
{
    return {{}, [](const void *context) noexcept -> std::unique_ptr<PcmProducer> {
                return std::unique_ptr<PcmProducer>(
                    new (std::nothrow) ChunkedProducer(*static_cast<const ChunkedInput *>(context)));
            }, &input};
}

Config config(uint16_t media)
{
    return {{media, testing_budget},
            {1, {1, 0, 40, 100, 0, 6}},
            30,
            30,
            30,
            40,
            pcm,
            4,
            Domain::control_bytes() + sizeof(ManualRuntime),
            {},
            1};
}

struct Fixture
{
    explicit Fixture(uint16_t media = 1, uint64_t instance = 1)
        : Fixture(config(media), producers, instance)
    {
    }

    Fixture(const Config &settings, std::span<const ProducerAdapter> adapters, uint64_t instance = 1,
            std::span<const CodecAdapter> decoder_profiles = codecs)
        : clock(new ManualClock()), runtime(new ManualRuntime()), sink(new FakeSink()),
          domain(instance, settings, {sources, decoder_profiles, adapters},
                 std::unique_ptr<Runtime>(runtime), std::unique_ptr<Clock>(clock),
                 std::unique_ptr<Sink>(sink)),
          service(domain), admin(domain.authority()), old_trace(trace), settings(settings)
    {
        trace = &calls;
        calls.clock = clock;
        REQUIRE(domain.initialization() == Error::None);
    }

    ~Fixture()
    {
        runtime->hold_reap = false;
        sink->close_result = SinkClose::Quiet;
        if (sink->device)
            CHECK(domain.discard_output(admin) == Error::None);
        CHECK(domain.request_shutdown(admin) == Error::None);
        for (size_t i = 0; i < 6; ++i)
            tick();
        CHECK(domain.shutdown() == Shutdown::Complete);
        CHECK(runtime->allocations == 0);
        CHECK(domain.usage().media.sessions == 0);
        CHECK(domain.usage().speech.sessions == 0);
        trace = old_trace;
    }

    Client client(LaneClass kind = LaneClass::Media)
    {
        const auto result = domain.register_client(admin, kind);
        REQUIRE(result.error == Error::None);
        return result.client;
    }
    void tick()
    {
        domain.pump();
        runtime->step_all();
        domain.pump();
    }
    void elapse_block()
    {
        clock->time += (settings.block_frames * ticks_per_second + settings.output.rate - 1) /
                       settings.output.rate;
    }
    Status status(Key key)
    {
        const auto result = service.status(key, key.client);
        REQUIRE(result.observation == Observation::Known);
        return result.status;
    }
    Key start(Client owner, Request request = {"first", 0, {}, StreamUse::Finite})
    {
        const auto result = service.play(owner, request);
        REQUIRE(result.error == Error::None);
        return result.key;
    }

    ManualClock *clock;
    ManualRuntime *runtime;
    FakeSink *sink;
    Domain domain;
    Service service;
    Admin admin;
    Trace calls;
    Trace *old_trace;
    const Config settings;
};

TEST_CASE("client identities, asynchronous admission, revocation and stop before dispatch")
{
    Fixture f;
    const auto owner = f.client();
    const auto other = f.client();
    CHECK(f.service.play({}, {"first", 0, {}, StreamUse::Finite}).error ==
          Error::Unauthorized);
    CHECK(f.domain.register_client({}, LaneClass::Media).error == Error::Unauthorized);
    CHECK(f.domain.request_shutdown({}) == Error::Unauthorized);
    CHECK(f.domain.revoke({}, owner) == Error::Unauthorized);
    const auto key = f.start(owner);
    CHECK(f.status(key).state == State::Accepted);
    CHECK(f.runtime->launches == 0);
    CHECK(f.service.stop(key, other) == Error::Unauthorized);
    CHECK(f.service.status(key, other).observation == Observation::Invalid);
    CHECK(f.service.stop(key, owner) == Error::None);
    f.tick();
    CHECK(f.runtime->launches == 0);
    CHECK(f.status(key).terminal == Terminal::Stopped);
    const auto live = f.start(owner);
    f.tick();
    CHECK(f.service.pause(key, owner) == Error::Stale);
    CHECK(f.domain.revoke(f.admin, owner) == Error::None);
    CHECK(f.service.status(live, owner).observation == Observation::Invalid);
    f.tick();
    const auto reused = f.client();
    CHECK(reused != owner);
    CHECK(f.service.play(owner, {}).error == Error::Unauthorized);
    Fixture separate(1, 2);
    CHECK(separate.service.play(reused, {}).error == Error::Unauthorized);
    CHECK(separate.domain.request_shutdown(f.admin) == Error::Unauthorized);
}

TEST_CASE("service submits the completed conversion prefix before its terminal failure")
{
    for (const auto locator : {"fake:convert-timeout", "fake:convert-failure"})
    {
        CAPTURE(locator);
        Fixture fixture;
        const auto owner = fixture.client();
        const auto key = fixture.start(owner, {locator, 0, 0});
        fixture.tick();
        fixture.tick();
        CHECK(fixture.status(key).submitted_frames == 1);
        CHECK(fixture.sink->last_sample == 7);
        fixture.tick();
        const auto status = fixture.status(key);
        CHECK(status.terminal == Terminal::Failed);
        CHECK(status.error == (std::string_view(locator) == "fake:convert-timeout"
                                   ? Error::Timeout : Error::Truncated));
        CHECK(status.submitted_frames == 1);
        CHECK(fixture.sink->writes == 1);
    }
}

TEST_CASE("a retired generation cannot submit a completed conversion prefix")
{
    Fixture fixture;
    const auto owner = fixture.client();
    const auto key = fixture.start(owner, {"fake:convert-failure", 0, 0});
    fixture.tick();
    Admission successor;
    SUBCASE("replacement cancels an in-flight pull")
    {
        fixture.calls.on_conversion_failure = [&] {
            successor = fixture.service.replace(key, owner, {"finite", 0});
        };
        fixture.runtime->step_all();
    }
    SUBCASE("replacement fences PCM already ready for rendering")
    {
        fixture.runtime->step_all();
        successor = fixture.service.replace(key, owner, {"finite", 0});
    }
    REQUIRE(successor.error == Error::None);
    fixture.domain.pump();
    CHECK(fixture.sink->writes == 0);
    fixture.tick();
    CHECK(fixture.status(key).terminal == Terminal::Replaced);
    CHECK(fixture.status(key).submitted_frames == 0);
}

TEST_CASE("speech can prime independently of a larger media FIFO")
{
    auto settings = config(1);
    settings.media.resources.psram = 4096;
    settings.prebuffer = 5000;
    settings.speech_prebuffer = 1;
    Fixture test(settings, producers);
    const auto media = test.start(test.client());
    const auto speech = test.start(test.client(LaneClass::Speech));
    test.tick();
    test.tick();
    CHECK(test.status(speech).submitted_frames > 0);
    CHECK(test.status(media).submitted_frames == 0);
    CHECK(test.domain.usage().speech.resources.psram <= 40);
    CHECK(test.domain.usage().media.resources.psram > 200);
}

TEST_CASE("capability-changing replacement reserves its successor without releasing a live slot")
{
    auto decoders = codecs;
    decoders[0].worker_stack_bytes = 32768;
    decoders[0].matches = [](std::span<const uint8_t>) noexcept { return true; };
    Fixture test(config(2), producers, 1, decoders);
    test.runtime->profiles = {{{32768, WorkerUse::Media}, {8192, WorkerUse::Media},
                               {8192, WorkerUse::Speech}}};
    const auto media = test.client();
    const auto other = test.client();
    const auto speech = test.client(LaneClass::Speech);
    const auto light = test.start(media);
    const auto notification = test.start(speech);
    test.tick();
    CHECK(test.runtime->workers[0] == nullptr);
    REQUIRE(test.runtime->workers[1] != nullptr);
    REQUIRE(test.runtime->workers[2] != nullptr);
    CHECK(test.service.replace(notification, speech, {"fake:heavy", 0, 0}).error ==
          Error::Capacity);
    const auto heavy = test.service.replace(light, media, {"fake:heavy", 0, 0});
    REQUIRE(heavy.error == Error::None);
    Request automatic{"fake:auto"};
    automatic.hints = CodecHints{};
    CHECK(test.service.play(other, automatic).error == Error::Capacity);
    CHECK(test.service.play(other, {}).error == Error::Capacity);

    test.runtime->hold_reap = true;
    test.tick();
    CHECK(test.runtime->workers[0] == nullptr);
    CHECK(test.runtime->workers[1] != nullptr);
    test.runtime->hold_reap = false;
    test.domain.pump();
    CHECK(test.runtime->workers[0] != nullptr);
    CHECK(test.runtime->workers[1] == nullptr);
    REQUIRE(test.service.play(other, {}).error == Error::None);
    CHECK(test.service.replace(heavy.key, media, {"fake:heavy", 0, 0}).error == Error::None);
}

TEST_CASE("a quarantined job keeps its slot while its successor reservation expires")
{
    auto decoders = codecs;
    decoders[0].worker_stack_bytes = 32768;
    Fixture test(config(2), producers, 1, decoders);
    test.runtime->profiles = {{{32768, WorkerUse::Media}, {8192, WorkerUse::Media},
                               {8192, WorkerUse::Speech}}};
    const auto media = test.client();
    const auto other = test.client();
    const auto light = test.start(media);
    test.tick();
    test.runtime->hold_reap = true;
    const auto heavy = test.service.replace(light, media, {"fake:heavy", 0, 0});
    REQUIRE(heavy.error == Error::None);
    test.clock->time += test.settings.retire_timeout;
    test.tick();
    CHECK(test.status(light).cleanup == Cleanup::Quarantined);
    CHECK(test.status(heavy.key).terminal == Terminal::RetirementDeadline);
    const auto next = test.service.play(other, {"second"});
    REQUIRE(next.error == Error::None);
    test.domain.pump();
    CHECK(test.runtime->workers[0] != nullptr);
    CHECK(test.runtime->workers[1] != nullptr);
}

TEST_CASE(
    "full-capacity replacement holds its entitlement and only latest accepted request starts")
{
    Fixture f;
    const auto owner = f.client();
    const auto other = f.client();
    const auto speech = f.client(LaneClass::Speech);
    const auto old = f.start(owner);
    f.tick();
    CHECK(f.service.play(other, {}).error == Error::Capacity);
    const auto voice = f.start(speech);
    CHECK(f.domain.usage().speech.sessions == 1);
    CHECK(f.service.replace(old, owner, {"x", 2, {}, StreamUse::Finite}).error ==
          Error::Capacity);
    CHECK(f.service.replace(old, owner, {"wrong:key", 0, 0, StreamUse::Finite}).error ==
          Error::Invalid);
    CHECK_FALSE(f.status(old).terminal.has_value());
    const auto next = f.service.replace(old, owner, {"second", 1, {}, StreamUse::Finite});
    REQUIRE(next.error == Error::None);
    CHECK(f.domain.usage().media.resources.psram == 35);
    CHECK(f.runtime->allocations == 1);
    CHECK(f.service.stop(old, owner) == Error::Stale);
    CHECK(f.service.play(other, {}).error == Error::Capacity);
    CHECK(f.service.replace(next.key, owner, {"wrong:key", 0, 0, StreamUse::Finite}).error ==
          Error::Invalid);
    const auto last = f.service.replace(next.key, owner, {"second", 0, {}, StreamUse::Finite});
    REQUIRE(last.error == Error::None);
    CHECK(f.status(next.key).terminal == Terminal::Superseded);
    f.tick();
    CHECK(f.status(old).terminal == Terminal::Replaced);
    CHECK(f.runtime->allocations == 2);
    CHECK(f.domain.usage().media.resources.psram == 20);
    CHECK(f.domain.usage().speech.sessions == 1);
    CHECK_FALSE(f.status(voice).terminal.has_value());
    CHECK(f.status(last.key).state == State::Opening);
}

TEST_CASE("replacement failures leave unrelated sessions running and permit retry")
{
    Fixture f(2);
    const auto owner = f.client();
    const auto unrelated = f.client();
    auto current = f.start(owner);
    const auto other = f.start(unrelated);
    f.tick();
    for (const auto locator : {"fake:open-failure", "fake:decoder-failure"})
    {
        const auto next =
            f.service.replace(current, owner, {locator, 0, 0, StreamUse::Finite});
        REQUIRE(next.error == Error::None);
        CHECK(f.status(next.key).state == State::Accepted);
        f.tick();
        f.tick();
        CHECK(f.status(next.key).terminal == Terminal::Failed);
        CHECK(
            f.status(next.key).error ==
            (std::string_view(locator) == "fake:open-failure" ? Error::Open : Error::Decode));
        CHECK(f.domain.usage().media.sessions == 1);
        CHECK_FALSE(f.status(other).terminal.has_value());
        current = f.start(owner);
        f.tick();
    }
    REQUIRE(f.calls.size == 3);
    CHECK(std::string_view(f.calls.destruction.data(), f.calls.size) == "sds");
}

TEST_CASE("a rejected worker or allocation startup restores all usage")
{
    Fixture f;
    const auto owner = f.client();
    f.runtime->fail_launch = true;
    const auto worker = f.start(owner);
    f.tick();
    CHECK(f.status(worker).error == Error::Worker);
    CHECK(f.runtime->allocations == 0);
    CHECK(f.domain.usage().media.sessions == 0);
    f.runtime->fail_launch = false;
    f.runtime->fail_alloc = true;
    const auto pcm_error = f.start(owner);
    f.tick();
    CHECK(f.status(pcm_error).error == Error::Allocation);
    CHECK(f.runtime->allocations == 0);
    f.runtime->fail_alloc = false;
    const auto adapter_error = f.start(owner, {"", 3, {}, StreamUse::Finite});
    f.tick();
    CHECK(f.status(adapter_error).error == Error::Allocation);
    CHECK(f.runtime->allocations == 0);
}

TEST_CASE("stop and shutdown terminalize replacements without executing pending work")
{
    Fixture f;
    const auto owner = f.client();
    for (const bool shutdown : {false, true})
    {
        const auto old = f.start(owner);
        f.tick();
        const auto before = f.runtime->launches;
        const auto next = f.service.replace(old, owner, {});
        REQUIRE(next.error == Error::None);
        if (shutdown)
            CHECK(f.domain.request_shutdown(f.admin) == Error::None);
        else
            CHECK(f.service.stop(next.key, owner) == Error::None);
        f.tick();
        CHECK(f.runtime->launches == before);
        CHECK(f.status(next.key).terminal ==
              (shutdown ? Terminal::Shutdown : Terminal::Stopped));
        CHECK(f.status(old).terminal == Terminal::Replaced);
        CHECK(f.domain.usage().media.sessions == 0);
    }
}

TEST_CASE("quarantine retains live entitlement across facade close and waits for reap")
{
    Fixture f;
    const auto owner = f.client();
    const auto other = f.client();
    const auto old = f.start(owner);
    f.tick();
    f.runtime->hold_reap = true;
    const auto successor = f.service.replace(old, owner, {"second", 1, {}, StreamUse::Finite});
    REQUIRE(successor.error == Error::None);
    f.clock->time += 31;
    f.tick();
    CHECK(f.status(old).cleanup == Cleanup::Quarantined);
    CHECK(f.status(successor.key).terminal == Terminal::RetirementDeadline);
    CHECK(f.status(successor.key).cleanup == Cleanup::Released);
    CHECK(f.domain.usage().media.resources.psram == 20);
    CHECK(f.runtime->allocations == 1);
    CHECK(f.service.play(other, {}).error == Error::Capacity);
    CHECK(f.domain.request_shutdown(f.admin) == Error::None);
    f.service.close();
    CHECK(f.domain.shutdown() == Shutdown::Quarantined);
    f.runtime->hold_reap = false;
    f.tick();
    CHECK(f.domain.shutdown() == Shutdown::Complete);
    CHECK(f.runtime->allocations == 0);
}

TEST_CASE("replacement uses the worker handoff time when collection follows the deadline")
{
    Fixture f;
    const auto owner = f.client();
    const auto old = f.start(owner);
    f.tick();
    const auto next = f.service.replace(old, owner, {});
    REQUIRE(next.error == Error::None);

    SUBCASE("handoff before the deadline permits replacement")
    {
        f.runtime->step_all();
        f.clock->time += 31;
        f.domain.pump();
        CHECK(f.status(old).terminal == Terminal::Replaced);
        CHECK(f.status(next.key).state == State::Opening);
        CHECK(f.runtime->launches == 2);
    }
    SUBCASE("handoff after the deadline fails both generations and releases the claim")
    {
        f.clock->time += 31;
        f.runtime->step_all();
        f.domain.pump();
        CHECK(f.status(old).terminal == Terminal::RetirementDeadline);
        CHECK(f.status(old).cleanup == Cleanup::Released);
        CHECK(f.status(next.key).terminal == Terminal::RetirementDeadline);
        CHECK(f.runtime->launches == 1);
        CHECK(f.runtime->allocations == 0);
        CHECK(f.domain.usage().media.sessions == 0);
    }
    SUBCASE("a pre-deadline reap miss cannot expire a timely handoff")
    {
        f.runtime->after_missed_reap = [&] {
            f.runtime->step_all();
            f.clock->time += 31;
        };
        f.domain.pump();
        f.runtime->after_missed_reap = {};
        CHECK(f.status(next.key).state == State::Accepted);
        f.domain.pump();
        CHECK(f.status(old).terminal == Terminal::Replaced);
        CHECK(f.status(next.key).state == State::Opening);
    }
}

TEST_CASE("retention is bounded across unpolled replacements and completion revisions")
{
    Fixture f;
    const auto owner = f.client();
    const auto first = f.start(owner);
    auto older = first;
    auto current = first;
    uint64_t last_revision = f.service.revision(owner);
    for (int i = 0; i < 60; ++i)
    {
        older = current;
        const auto result = f.service.replace(current, owner, {});
        REQUIRE(result.error == Error::None);
        current = result.key;
        CHECK(f.status(older).terminal == Terminal::Superseded);
        CHECK(f.service.revision(owner) > last_revision);
        last_revision = f.service.revision(owner);
    }
    CHECK(f.service.status(first, owner).observation == Observation::Evicted);
    CHECK(f.service.status({owner, current.generation + 1}, owner).observation ==
          Observation::Invalid);
    CHECK(f.status(older).terminal == Terminal::Superseded);
    CHECK(f.status({owner, current.generation - 2}).terminal == Terminal::Superseded);
    CHECK(f.service.status({owner, current.generation - 3}, owner).observation ==
          Observation::Evicted);
    CHECK(f.service.stop(current, owner) == Error::None);
    f.tick();
    CHECK(f.status(current).terminal == Terminal::Stopped);
    CHECK(f.runtime->launches == 0);
}

TEST_CASE("source starvation, short reads, EOF evidence and errors survive the decoder")
{
    for (const auto locator : {"fake:recover", "fake:starve", "fake:ambiguous",
                               "fake:source-failure", "fake:masked-failure"})
    {
        Fixture f;
        const auto owner = f.client();
        const auto key =
            f.start(owner, {locator, 0, 0,
                            std::string_view(locator) == "fake:recover" ? StreamUse::Finite
                                                                        : StreamUse::Live});
        f.tick();
        f.tick();
        const std::string_view name{locator};
        if (name == "fake:recover" || name == "fake:starve")
            CHECK(f.status(key).state == State::Buffering);
        if (name == "fake:starve")
            f.clock->time += 31;
        f.tick();
        f.tick();
        if (name == "fake:recover")
        {
            CHECK(f.status(key).terminal == Terminal::Completed);
            CHECK(f.status(key).evidence == EndEvidence::FramingComplete);
            CHECK(f.domain.route_status().accepted_frames == 1);
            CHECK(f.sink->last_sample == 7);
        }
        if (name == "fake:starve")
            CHECK(f.status(key).error == Error::Timeout);
        if (name == "fake:ambiguous")
        {
            CHECK(f.status(key).terminal == Terminal::LiveDisconnected);
            CHECK(f.status(key).evidence == EndEvidence::CloseDelimited);
        }
        if (name == "fake:source-failure" || name == "fake:masked-failure")
            CHECK(f.status(key).error == Error::Truncated);
        CHECK(f.runtime->allocations == 0);
    }
}

TEST_CASE("starvation and recovery leave the other stream and both counters independent")
{
    auto settings = config(2);
    settings.read_timeout = 1000;
    Fixture fixture(settings, producers);
    const auto owner = fixture.client();
    const auto other_owner = fixture.client();
    const auto recovering = fixture.start(owner, {"fake:recover", 0, 0});
    const auto other = fixture.start(other_owner);
    fixture.tick();
    fixture.tick();
    CHECK(fixture.status(recovering).state == State::Buffering);
    CHECK(fixture.status(recovering).submitted_frames == 0);
    CHECK(fixture.sink->samples.empty());
    ++fixture.clock->time;
    fixture.domain.pump();
    CHECK(fixture.sink->samples == std::vector<int16_t>{11, 11, 11, 11});
    fixture.elapse_block();
    fixture.tick();
    CHECK(fixture.status(recovering).submitted_frames == 1);
    CHECK(fixture.sink->samples.back() == 18);
    fixture.elapse_block();
    fixture.tick();
    CHECK(fixture.status(recovering).terminal == Terminal::Completed);
    CHECK(fixture.status(other).submitted_frames > 5);
    CHECK(fixture.sink->opens == 1);
    CHECK(fixture.sink->closes == 0);
}

TEST_CASE("a starved media worker cannot block another admitted worker")
{
    Fixture f(2);
    const auto a = f.client();
    const auto b = f.client();
    const auto starved = f.start(a, {"fake:starve", 0, 0, StreamUse::Finite});
    const auto other = f.start(b);
    f.tick();
    f.tick();
    ++f.clock->time;
    for (int i = 0; i < 6; ++i)
        f.tick();
    CHECK(f.status(starved).state == State::Buffering);
    CHECK(f.status(other).submitted_frames > 0);
    CHECK(f.service.stop(starved, a) == Error::None);
    f.tick();
    CHECK(f.status(starved).terminal == Terminal::Stopped);
    CHECK(f.status(other).state == State::Running);
}

TEST_CASE("two media rates mix with a speech overlay and complete independently")
{
    constexpr std::array<int16_t, 3> slow_samples{12000, 12000, 12000};
    std::array<int16_t, 16> fast_samples;
    fast_samples.fill(8000);
    constexpr std::array<int16_t, 3> voice_samples{4000, 4000, 4000};
    const PcmMemory slow{{11025, 1}, slow_samples};
    const PcmMemory fast{{44100, 1}, fast_samples};
    const PcmMemory voice{pcm, voice_samples};
    const std::array adapters{memory_pcm_producer(slow), memory_pcm_producer(fast),
                              memory_pcm_producer(voice)};
    Fixture fixture(config(2), adapters);
    CHECK(fixture.domain.set_master_gain(fixture.admin, {500}) == Error::None);
    const auto first = fixture.start(fixture.client(), {.locator = "slow", .gain = {500}});
    const auto second = fixture.start(fixture.client(), {"fast", 1});
    const auto speech = fixture.start(fixture.client(LaneClass::Speech),
                                      {.locator = "voice", .adapter = 2, .gain = {500}});
    fixture.tick();
    fixture.tick();
    CHECK(fixture.sink->samples == std::vector<int16_t>{8000, 8000, 8000});
    CHECK(fixture.domain.route_status().accepted_frames == 3);
    CHECK(fixture.status(first).submitted_frames == 3);
    CHECK(fixture.status(second).submitted_frames == 3);
    CHECK(fixture.status(speech).submitted_frames == 3);
    for (size_t step = 0; step < 8; ++step)
    {
        fixture.elapse_block();
        fixture.tick();
    }
    CHECK(fixture.sink->samples ==
          std::vector<int16_t>{8000, 8000, 8000, 7000, 7000, 7000, 4000, 4000});
    CHECK(fixture.status(first).terminal == Terminal::Completed);
    CHECK(fixture.status(second).terminal == Terminal::Completed);
    CHECK(fixture.status(speech).terminal == Terminal::Completed);
    CHECK(fixture.status(first).submitted_frames == 6);
    CHECK(fixture.status(second).submitted_frames == 8);
    CHECK(fixture.status(speech).submitted_frames == 3);
    CHECK(fixture.domain.route_status().accepted_frames == 8);
    CHECK(fixture.sink->opens == 1);
}

TEST_CASE("partial sink acceptance and mixed presentation complete a short generation independently")
{
    auto settings = config(2);
    settings.sink_timeout = 2000;
    Fixture test(settings, producers);
    test.sink->quality = PresentationQuality::Exact;
    test.sink->limit = 1;
    const auto media = test.start(test.client());
    const auto overlay = test.start(test.client(LaneClass::Speech), {"finite"});
    test.tick();
    test.tick();
    REQUIRE(test.domain.route_status().accepted_frames == 1);
    CHECK(test.status(overlay).produced_frames == 4);
    CHECK(test.status(overlay).queued_frames == 3);
    CHECK(test.status(overlay).presentation.presented_frames == 0);
    const auto prefix = test.service.fence(overlay, overlay.client);
    REQUIRE(prefix.has_value());
    CHECK(test.service.poll(*prefix, overlay.client, FenceRequirement::Exact) == FenceResult::Pending);
    test.sink->observation = {PresentationQuality::Exact, 1, 0};
    test.domain.pump();
    CHECK(test.service.poll(*prefix, overlay.client, FenceRequirement::Exact) == FenceResult::Pending);
    for (size_t step = 0; step < 6; ++step)
    {
        test.elapse_block();
        test.tick();
    }
    const auto tail = test.service.fence(overlay, overlay.client);
    REQUIRE(tail.has_value());
    CHECK(test.status(overlay).submitted_frames == 4);
    CHECK(test.status(overlay).queued_frames == 0);
    CHECK_FALSE(test.status(overlay).terminal.has_value());
    CHECK(test.status(overlay).cleanup == Cleanup::Released);
    CHECK(test.sink->primes == 1);
    test.sink->observation = {PresentationQuality::Exact, tail->frame_end, prefix->frame_end};
    test.domain.pump();
    CHECK(test.service.poll(*prefix, overlay.client, FenceRequirement::Exact) == FenceResult::Presented);
    CHECK(test.service.poll(*tail, overlay.client, FenceRequirement::Exact) == FenceResult::Pending);
    test.sink->observation.presented_end = tail->frame_end;
    test.domain.pump();
    CHECK(test.status(overlay).terminal == Terminal::Completed);
    CHECK(test.status(overlay).presentation.presented_frames == 4);
    CHECK(test.status(media).submitted_frames > 4);
    CHECK_FALSE(test.status(media).terminal.has_value());
    CHECK(test.sink->closes == 0);
}

TEST_CASE("pause and seek leave committed tails in the shared route")
{
    constexpr std::array<int16_t, 32> samples{};
    const PcmMemory memory{pcm, samples};
    const std::array adapters{memory_pcm_producer(memory), producers.front()};
    auto settings = config(2);
    settings.sink_timeout = 2000;
    settings.retire_timeout = 2000;
    Fixture test(settings, adapters);
    test.sink->quality = PresentationQuality::Estimated;
    const auto media = test.start(test.client());
    const auto other = test.start(test.client(), {"first", 1});
    test.tick();
    test.tick();
    const auto before_pause = test.service.fence(media, media.client);
    REQUIRE(before_pause.has_value());
    CHECK(test.service.pause(media, media.client) == Error::None);
    test.elapse_block();
    test.tick();
    test.sink->observation = {PresentationQuality::Estimated, before_pause->frame_end,
                              before_pause->frame_end, PresentationWindow{5, 10}};
    test.domain.pump();
    CHECK(test.service.poll(*before_pause, media.client, FenceRequirement::Exact) == FenceResult::Unavailable);
    CHECK(test.service.poll(*before_pause, media.client, FenceRequirement::AllowEstimate) ==
          FenceResult::Presented);
    CHECK(test.status(media).submitted_frames == before_pause->frame_end);
    CHECK(test.status(other).submitted_frames > test.status(media).submitted_frames);
    CHECK(test.service.resume(media, media.client) == Error::None);
    test.elapse_block();
    test.tick();
    const auto before_seek = test.service.fence(media, media.client);
    REQUIRE(before_seek.has_value());
    REQUIRE(before_seek->frame_end > before_pause->frame_end);
    const auto successor = test.service.seek(media, media.client, 24);
    REQUIRE(successor.error == Error::None);
    test.elapse_block();
    test.tick();
    CHECK(test.status(media).terminal == Terminal::Seeked);
    CHECK(test.service.poll(*before_seek, media.client, FenceRequirement::AllowEstimate) ==
          FenceResult::Pending);
    test.sink->observation = {PresentationQuality::Estimated, before_seek->frame_end,
                              before_seek->frame_end, PresentationWindow{11, 20}};
    test.domain.pump();
    CHECK(test.service.poll(*before_seek, media.client, FenceRequirement::AllowEstimate) ==
          FenceResult::Presented);
    CHECK(test.status(successor.key).presentation.presented_frames == 0);
    CHECK(test.status(successor.key).native_start_frame == 24);
    CHECK(test.sink->closes == 0);
}

TEST_CASE("a fence waiter can observe progress from a different coordinator thread")
{
    Fixture test;
    test.sink->quality = PresentationQuality::Exact;
    const auto key = test.start(test.client());
    test.tick();
    test.tick();
    const auto fence = test.service.fence(key, key.client);
    REQUIRE(fence.has_value());
    class SteadyTestClock final : public Clock
    {
    public:
        Tick now() const noexcept override
        {
            using namespace std::chrono;
            return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
        }
    } clock;
    const std::atomic<bool> cancel{false};
    const Operation operation{clock, cancel, clock.now() + ticks_per_second};
    std::atomic<bool> waiting{false};
    FenceResult result = FenceResult::Unavailable;
    std::thread waiter([&]
    {
        waiting.store(true);
        result = test.service.wait(*fence, key.client, FenceRequirement::Exact, operation);
    });
    while (!waiting.load())
        std::this_thread::yield();
    test.sink->observation = {PresentationQuality::Exact, fence->frame_end, fence->frame_end};
    test.domain.pump();
    waiter.join();
    CHECK(result == FenceResult::Presented);
}

TEST_CASE("replacement during a partial write records the committed prefix for the retired key")
{
    auto settings = config(2);
    settings.retire_timeout = 2000;
    settings.sink_timeout = 2000;
    Fixture test(settings, producers);
    test.sink->quality = PresentationQuality::Exact;
    const auto key = test.start(test.client());
    const auto other = test.start(test.client());
    test.tick();
    test.tick();
    const auto prior = test.status(key).submitted_frames;
    REQUIRE(prior > 0);
    test.sink->limit = 1;
    Admission replacement;
    test.sink->during_write = [&]
    {
        if (!replacement.key.generation)
            replacement = test.service.replace(key, key.client, {"second"});
    };
    test.elapse_block();
    test.runtime->step_all();
    test.domain.pump();
    test.sink->during_write = {};
    REQUIRE(replacement.error == Error::None);
    REQUIRE(replacement.key.generation > key.generation);
    const auto fence = test.service.fence(key, key.client);
    REQUIRE(fence.has_value());
    CHECK(test.status(key).submitted_frames == prior + 1);
    test.tick();
    CHECK(test.status(key).terminal == Terminal::Replaced);
    CHECK(test.service.poll(*fence, key.client, FenceRequirement::Exact) == FenceResult::Pending);
    test.sink->observation = {PresentationQuality::Exact, fence->frame_end, fence->frame_end};
    test.domain.pump();
    CHECK(test.service.poll(*fence, key.client, FenceRequirement::Exact) == FenceResult::Presented);
    CHECK(test.status(replacement.key).presentation.presented_frames == 0);
    CHECK(test.status(other).submitted_frames > prior);
    CHECK(test.sink->closes == 0);
}

TEST_CASE("discard or DMA failure preserves proven prefixes and ends uncertain fences")
{
    Fixture test;
    test.sink->quality = PresentationQuality::Exact;
    const auto key = test.start(test.client());
    test.tick();
    test.tick();
    const auto prefix = test.service.fence(key, key.client);
    REQUIRE(prefix.has_value());
    test.sink->observation = {PresentationQuality::Exact, prefix->frame_end, prefix->frame_end};
    test.elapse_block();
    test.tick();
    const auto tail = test.service.fence(key, key.client);
    REQUIRE(tail.has_value());
    REQUIRE(tail->frame_end > prefix->frame_end);
    FenceResult lost = FenceResult::Invalidated;
    SUBCASE("route owner discards and starts a new epoch")
    {
        CHECK(test.domain.discard_output({}) == Error::Unauthorized);
        CHECK(test.domain.discard_output(test.admin) == Error::None);
        test.tick();
        CHECK(test.domain.route_status().discarded_tails == 1);
        CHECK(test.domain.route_status().error == Error::None);
        const auto next = test.start(key.client);
        test.elapse_block();
        test.tick();
        CHECK(test.domain.route_status().epoch == tail->epoch + 1);
        auto stale = *tail;
        stale.key = next;
        CHECK(test.service.poll(stale, next.client, FenceRequirement::Exact) == FenceResult::Unavailable);
    }
    SUBCASE("DMA discontinuity")
    {
        lost = FenceResult::OutputError;
        test.sink->fault_error = Error::Output;
        test.sink->close_result = SinkClose::Discarded;
        test.tick();
        CHECK(test.domain.route_status().error == Error::Output);
    }
    CHECK(test.service.poll(*prefix, key.client, FenceRequirement::Exact) == FenceResult::Presented);
    CHECK(test.service.poll(*tail, key.client, FenceRequirement::Exact) == lost);
}

TEST_CASE("a stalled presentation expires without reporting a normal completion")
{
    Fixture test;
    test.sink->quality = PresentationQuality::Exact;
    const auto key = test.start(test.client(), {"finite"});
    test.tick();
    test.tick();
    test.tick();
    test.tick();
    const auto fence = test.service.fence(key, key.client);
    REQUIRE(fence.has_value());
    const std::atomic<bool> active{false};
    const std::atomic<bool> cancelled{true};
    CHECK(test.service.wait(*fence, key.client, FenceRequirement::Exact,
                            {*test.clock, active, test.clock->now()}) == FenceResult::TimedOut);
    CHECK(test.service.wait(*fence, key.client, FenceRequirement::Exact,
                            {*test.clock, cancelled, UINT64_MAX}) == FenceResult::Cancelled);
    test.clock->time += test.settings.sink_timeout;
    test.tick();
    CHECK(test.status(key).terminal == Terminal::Failed);
    CHECK(test.status(key).presentation.tail == FenceResult::OutputError);
}

TEST_CASE("alternating uneven refills give two aligned 20-frame streams one route interval")
{
    auto settings = config(2);
    settings.output = {1000, 1};
    settings.prebuffer = 12000;
    std::array<int16_t, 20> first;
    std::array<int16_t, 20> second;
    std::vector<int16_t> expected;
    for (size_t frame = 0; frame < first.size(); ++frame)
    {
        first[frame] = 10 + frame;
        second[frame] = 100 + frame;
        expected.push_back(first[frame] + second[frame]);
    }
    const ChunkedInput fast{settings.output, first, 3, first.size()};
    const ChunkedInput slow{settings.output, second, 2, second.size()};
    const std::array adapters{chunked_pcm(fast), chunked_pcm(slow)};
    Fixture fixture(settings, adapters);
    SUBCASE("accept every offer") {}
    SUBCASE("accept solo or mixed prefixes with backpressure") { fixture.sink->limit = 1; }

    const auto first_key = fixture.start(fixture.client());
    const auto second_key = fixture.start(fixture.client(), {"slow", 1});
    fixture.tick();
    for (size_t step = 0; step < 5; ++step)
    {
        fixture.runtime->step(0);
        fixture.domain.pump();
        fixture.runtime->step(1);
        fixture.domain.pump();
    }
    CHECK(fixture.sink->samples.empty());
    fixture.runtime->step(1);
    fixture.domain.pump();
    const auto limit = fixture.sink->limit;
    for (size_t block = 0; block < 5; ++block)
    {
        // Alternate refill order and withhold the slow worker for the second quantum.
        const size_t lead = block % 2;
        for (size_t step = 0; step < 4; ++step)
            for (const auto worker : {lead, 1 - lead})
            {
                if (block != 1 || worker == 0)
                    fixture.runtime->step(worker);
                fixture.domain.pump();
            }
        REQUIRE(fixture.sink->samples.size() == (block + 1) * settings.block_frames);
        for (size_t step = 0; step < 4; ++step)
            fixture.domain.pump();
        CHECK(fixture.sink->samples.size() == (block + 1) * settings.block_frames);
        if (block != 4)
        {
            fixture.sink->limit = 0;
            fixture.elapse_block();
            fixture.domain.pump();
            CHECK(fixture.sink->samples.size() == (block + 1) * settings.block_frames);
            fixture.sink->limit = limit;
        }
    }
    fixture.tick();
    fixture.tick();
    CHECK(fixture.sink->samples == expected);
    CHECK(fixture.status(first_key).submitted_frames == 20);
    CHECK(fixture.status(second_key).submitted_frames == 20);
    CHECK(fixture.status(first_key).terminal == Terminal::Completed);
    CHECK(fixture.status(second_key).terminal == Terminal::Completed);
    CHECK(fixture.domain.route_status().accepted_frames == 20);
}

TEST_CASE("a running track can underrun, rebuffer, and fail while its peer continues")
{
    auto settings = config(2);
    settings.output = {1000, 1};
    settings.prebuffer = 8000;
    settings.read_timeout = 25000;
    std::array<int16_t, 80> steady;
    std::array<int16_t, 40> intermittent;
    steady.fill(10);
    intermittent.fill(20);
    const ChunkedInput healthy{settings.output, steady, 4, steady.size()};
    ChunkedInput stalling{settings.output, intermittent, 4, 8};
    const std::array adapters{chunked_pcm(healthy), chunked_pcm(stalling)};
    Fixture fixture(settings, adapters);
    const auto first = fixture.start(fixture.client());
    const auto second = fixture.start(fixture.client(), {"stalling", 1});
    fixture.tick();
    fixture.tick();
    fixture.tick();
    REQUIRE(fixture.sink->samples == std::vector<int16_t>(4, 30));
    fixture.elapse_block();
    fixture.tick();
    CHECK(fixture.sink->samples == std::vector<int16_t>(8, 30));
    fixture.tick();
    CHECK(fixture.status(second).submitted_frames == 8);
    fixture.elapse_block();
    fixture.tick();
    CHECK(fixture.status(second).state == State::Buffering);
    CHECK(fixture.sink->samples.back() == 10);

    stalling.available = 16;
    fixture.runtime->step(1);
    fixture.elapse_block();
    fixture.domain.pump();
    CHECK(fixture.status(second).submitted_frames == 8);
    CHECK(fixture.sink->samples.back() == 10);
    fixture.runtime->step(1);
    fixture.elapse_block();
    fixture.tick();
    CHECK(fixture.sink->samples.back() == 30);
    CHECK(fixture.status(second).submitted_frames == 12);
    fixture.elapse_block();
    fixture.tick();
    CHECK(fixture.status(second).submitted_frames == 16);

    for (size_t block = 0; block < 10; ++block)
    {
        fixture.elapse_block();
        fixture.tick();
        CHECK(fixture.sink->samples.back() == 10);
    }
    CHECK(fixture.status(second).terminal == Terminal::Failed);
    CHECK(fixture.status(second).error == Error::Timeout);
    CHECK(fixture.status(first).submitted_frames == 64);
    CHECK(fixture.sink->opens == 1);
}

TEST_CASE("new aligned tracks prime together when a paused job keeps the route open")
{
    auto settings = config(2);
    settings.output = {1000, 1};
    settings.prebuffer = 8000;
    std::array<int16_t, 20> speaking;
    std::array<int16_t, 20> first;
    std::array<int16_t, 20> second;
    speaking.fill(10);
    first.fill(20);
    second.fill(30);
    const ChunkedInput speech{settings.output, speaking, 4, speaking.size()};
    const ChunkedInput fast{settings.output, first, 4, first.size()};
    const ChunkedInput slow{settings.output, second, 4, second.size()};
    const std::array adapters{chunked_pcm(speech), chunked_pcm(fast), chunked_pcm(slow)};
    Fixture fixture(settings, adapters);
    const auto held = fixture.start(fixture.client(LaneClass::Speech));
    for (size_t step = 0; step < 4; ++step)
        fixture.tick();
    REQUIRE(fixture.service.pause(held, held.client) == Error::None);
    const auto early = fixture.start(fixture.client(), {"fast", 1});
    const auto late = fixture.start(fixture.client(), {"slow", 2});
    fixture.elapse_block();
    fixture.tick();
    for (size_t step = 0; step < 3; ++step)
    {
        fixture.runtime->step(1);
        fixture.domain.pump();
    }
    CHECK(fixture.sink->samples == std::vector<int16_t>(4, 10));
    CHECK(fixture.status(early).submitted_frames == 0);
    fixture.runtime->step(2);
    fixture.runtime->step(2);
    fixture.domain.pump();
    CHECK(fixture.sink->samples == std::vector<int16_t>{10, 10, 10, 10, 50, 50, 50, 50});
    CHECK(fixture.status(early).submitted_frames == 4);
    CHECK(fixture.status(late).submitted_frames == 4);
    CHECK(fixture.sink->opens == 1);
}

TEST_CASE("PCM FIFO storage is charged before dispatch and stays bounded under backpressure")
{
    auto settings = config(2);
    settings.prebuffer = 1360;
    constexpr uint32_t fifo_bytes = (30 + 4) * sizeof(int16_t);
    settings.media.resources.psram = fifo_bytes + producers[0].cost.psram;
    settings.speech.resources.psram = settings.media.resources.psram;
    Fixture fixture(settings, producers);
    size_t allocated_frames = 34;
    SUBCASE("requested rate") {}
    SUBCASE("higher negotiated rate is capped at the reserved frame count")
    {
        fixture.sink->override_format = Format{44100, 1};
    }
    SUBCASE("lower negotiated rate reduces the actual allocation")
    {
        fixture.sink->override_format = Format{11025, 1};
        allocated_frames = 19;
    }
    const auto media = fixture.start(fixture.client());
    CHECK(fixture.domain.usage().media.resources.psram == settings.media.resources.psram);
    CHECK(fixture.service.play(fixture.client(), {}).error == Error::Capacity);
    const auto speech = fixture.start(fixture.client(LaneClass::Speech));
    CHECK(fixture.domain.usage().speech.resources.psram == settings.speech.resources.psram);
    fixture.sink->limit = 0;
    for (size_t step = 0; step < 30; ++step)
        fixture.tick();
    CHECK(fixture.runtime->allocations == 2);
    CHECK(fixture.runtime->largest_allocation == allocated_frames);
    CHECK(fixture.sink->writes > 0);
    CHECK(fixture.domain.route_status().accepted_frames == 0);
    CHECK(fixture.service.stop(media, media.client) == Error::None);
    fixture.sink->limit = 4;
    fixture.tick();
    CHECK(fixture.domain.usage().media.resources.psram == 0);
    CHECK(fixture.status(speech).submitted_frames == 4);
}

TEST_CASE("render pacing keeps fractional quantum time and caps the burst after idle")
{
    auto settings = config(1);
    settings.output = {1000, 1};
    settings.prebuffer = 16000;
    std::array<int16_t, 80> samples;
    samples.fill(10);
    const PcmMemory memory{settings.output, samples};
    const std::array adapters{memory_pcm_producer(memory)};
    Fixture fixture(settings, adapters);
    const auto key = fixture.start(fixture.client());
    for (size_t step = 0; step < 6; ++step)
        fixture.tick();
    REQUIRE(fixture.status(key).submitted_frames == 4);
    for (size_t step = 0; step < 10; ++step)
    {
        fixture.clock->time += 3000;
        fixture.tick();
    }
    CHECK(fixture.status(key).submitted_frames == 32);

    REQUIRE(fixture.service.pause(key, key.client) == Error::None);
    fixture.clock->time += ticks_per_second;
    fixture.tick();
    REQUIRE(fixture.service.resume(key, key.client) == Error::None);
    for (size_t step = 0; step < 8; ++step)
        fixture.tick();
    CHECK(fixture.status(key).submitted_frames == 40);
}

TEST_CASE("late start, pause, seek and replacement preserve only eligible buffered PCM")
{
    auto settings = config(2);
    settings.output = {1000, 1};
    settings.prebuffer = 8000;
    std::array<int16_t, 64> steady;
    std::array<int16_t, 32> changeable;
    constexpr std::array<int16_t, 6> replacement{200, 201, 202, 203, 204, 205};
    steady.fill(10);
    for (size_t index = 0; index < changeable.size(); ++index)
        changeable[index] = 100 + index;
    const PcmMemory continuing{settings.output, steady};
    const PcmMemory original{settings.output, changeable};
    const PcmMemory successor{settings.output, replacement};
    const std::array adapters{memory_pcm_producer(continuing), memory_pcm_producer(original),
                              memory_pcm_producer(successor)};
    Fixture fixture(settings, adapters);
    const auto media = fixture.client();
    const auto other = fixture.start(fixture.client());
    const auto fill = [&] {
        for (size_t step = 0; step < 6; ++step)
            fixture.tick();
    };
    const auto play_block = [&] {
        fixture.elapse_block();
        fill();
    };

    fill();
    REQUIRE(fixture.sink->samples == std::vector<int16_t>(4, 10));
    const auto first = fixture.start(media, {"original", 1});
    fill();
    play_block();
    REQUIRE(fixture.sink->samples.back() == 113);
    REQUIRE(fixture.service.pause(first, media) == Error::None);
    play_block();
    CHECK(fixture.sink->samples.back() == 10);
    CHECK(fixture.status(first).submitted_frames == 4);
    REQUIRE(fixture.service.resume(first, media) == Error::None);
    play_block();
    CHECK(fixture.sink->samples.back() == 117);

    REQUIRE(fixture.service.pause(first, media) == Error::None);
    const auto seek = fixture.service.seek(first, media, 20);
    REQUIRE(seek.error == Error::None);
    fill();
    CHECK(fixture.status(first).terminal == Terminal::Seeked);
    CHECK(fixture.status(first).submitted_frames == 8);
    CHECK(fixture.status(seek.key).state == State::Paused);
    REQUIRE(fixture.service.resume(seek.key, media) == Error::None);
    play_block();
    CHECK(fixture.sink->samples.back() == 133);

    const auto replaced = fixture.service.replace(seek.key, media, {"replacement", 2});
    REQUIRE(replaced.error == Error::None);
    fill();
    CHECK(fixture.status(seek.key).terminal == Terminal::Replaced);
    play_block();
    play_block();
    CHECK(fixture.status(replaced.key).terminal == Terminal::Completed);
    CHECK(fixture.status(replaced.key).submitted_frames == 6);
    CHECK(fixture.status(other).submitted_frames == 28);
    CHECK(fixture.sink->opens == 1);
    CHECK(fixture.sink->samples == std::vector<int16_t>{10, 10, 10, 10, 110, 111, 112, 113,
                                                        10, 10, 10, 10, 114, 115, 116, 117,
                                                        130, 131, 132, 133, 210, 211, 212, 213,
                                                        214, 215, 10, 10});
}

TEST_CASE("stereo mix saturates only after summing both tracks and applying master gain")
{
    constexpr Format stereo{22050, 2};
    constexpr std::array<int16_t, 4> first_samples{30000, -30000, 30000, -30000};
    constexpr std::array<int16_t, 4> second_samples{30000, -30000, -20000, 20000};
    const PcmMemory first{stereo, first_samples};
    const PcmMemory second{stereo, second_samples};
    const std::array adapters{memory_pcm_producer(first), memory_pcm_producer(second)};
    auto settings = config(2);
    settings.output = stereo;
    std::vector<int16_t> expected{32767, -32768, 10000, -10000};
    SUBCASE("master attenuation supplies headroom before clipping")
    {
        settings.master_gain = {500};
        expected = {30000, -30000, 5000, -5000};
    }
    Fixture fixture(settings, adapters);
    fixture.start(fixture.client(), {"first", 0});
    fixture.start(fixture.client(), {"second", 1});
    fixture.tick();
    fixture.tick();
    CHECK(fixture.sink->samples == expected);
}

TEST_CASE("partial mixed writes account for an accepted prefix and fence a stopped track")
{
    Fixture fixture(2);
    const auto owner = fixture.client();
    const auto other_owner = fixture.client();
    const auto first = fixture.start(owner);
    const auto second = fixture.start(other_owner, {"second", 0});
    fixture.sink->limit = 1;
    fixture.sink->during_write = [&] { CHECK(fixture.service.stop(first, owner) == Error::None); };
    fixture.tick();
    fixture.tick();
    fixture.sink->during_write = {};
    CHECK(fixture.sink->samples == std::vector<int16_t>{32});
    CHECK(fixture.status(first).submitted_frames == 1);
    CHECK(fixture.status(second).submitted_frames == 1);
    fixture.sink->limit = 8;
    fixture.domain.pump();
    CHECK(fixture.sink->samples == std::vector<int16_t>{32, 21, 21, 21});
    CHECK(fixture.status(second).submitted_frames == 4);
    CHECK(fixture.domain.route_status().accepted_frames == 4);
    CHECK(fixture.sink->opens == 1);
}

TEST_CASE("gain ramps follow accepted frames across stalls, partial writes and pause")
{
    constexpr Format format{800, 1};
    constexpr std::array<int16_t, 12> samples{8000, 8000, 8000, 8000, 8000, 8000,
                                              8000, 8000, 8000, 8000, 8000, 8000};
    const PcmMemory memory{format, samples};
    const std::array adapters{memory_pcm_producer(memory)};
    auto settings = config(2);
    settings.output = format;
    Fixture fixture(settings, adapters);
    const auto owner = fixture.client();
    const auto other = fixture.client();
    const auto first = fixture.start(owner);
    const auto second = fixture.start(other, {.locator = "second", .gain = {500}});
    CHECK(fixture.service.set_gain(second, owner, {250}) == Error::Unauthorized);
    CHECK(fixture.service.set_gain(second, other, {1001}) == Error::Invalid);
    CHECK(fixture.domain.set_master_gain({}, {500}) == Error::Unauthorized);
    CHECK(fixture.domain.set_master_gain(fixture.admin, {1001}) == Error::Invalid);
    fixture.tick();
    fixture.sink->limit = 1;
    fixture.tick();
    CHECK(fixture.sink->samples == std::vector<int16_t>{12000});
    CHECK(fixture.service.set_gain(first, owner, {0}) == Error::None);
    CHECK(fixture.status(first).gain.permille == 0);
    fixture.sink->limit = 0;
    fixture.domain.pump();
    fixture.domain.pump();
    fixture.sink->limit = 1;
    fixture.domain.pump();
    CHECK(fixture.sink->samples == std::vector<int16_t>{12000, 10000});
    CHECK(fixture.service.pause(first, owner) == Error::None);
    CHECK(fixture.domain.set_master_gain(fixture.admin, {500}) == Error::None);
    fixture.domain.pump();
    CHECK(fixture.sink->samples.back() == 3500);
    CHECK(fixture.status(first).submitted_frames == 2);
    CHECK(fixture.service.resume(first, owner) == Error::None);
    fixture.domain.pump();
    CHECK(fixture.sink->samples == std::vector<int16_t>{12000, 10000, 3500, 6000});
    CHECK(fixture.status(first).submitted_frames == 3);
    CHECK(fixture.status(second).submitted_frames == 4);
    CHECK(fixture.domain.route_status().master_gain.permille == 500);
}

TEST_CASE("permille gain accumulation preserves unity at both PCM limits")
{
    using audio::detail::Mixer;
    constexpr std::array<int16_t, 4> samples{32767, -32768, 32766, -32767};
    constexpr std::array combinations{
        std::array<uint16_t, 3>{6, 6, 988},
        std::array<uint16_t, 3>{1, 1, 998},
        std::array<uint16_t, 3>{333, 333, 334},
        std::array<uint16_t, 3>{167, 345, 488},
        std::array<uint16_t, 3>{0, 0, 1000},
        std::array<uint16_t, 3>{0, 0, 999},
        std::array<uint16_t, 3>{750, 750, 500},
        std::array<uint16_t, 3>{1000, 1000, 1000},
    };
    Mixer mixer;
    std::array<int16_t, samples.size()> output{};
    for (const auto &levels : combinations)
        for (const uint16_t master_level : {1000, 500, 0})
        {
            Mixer::Ramp master;
            master.reset({master_level});
            mixer.clear(samples.size());
            for (const auto level : levels)
            {
                Mixer::Ramp track;
                track.reset({level});
                mixer.add({pcm, samples}, track);
            }
            mixer.output({pcm, output}, master);
            const auto total = (levels[0] + levels[1] + levels[2]) * master_level;
            for (size_t index = 0; index < samples.size(); ++index)
            {
                const auto target = std::round(samples[index] * (total / 1000000.0));
                CHECK(output[index] == std::clamp(target, -32768.0, 32767.0));
            }
        }
}

TEST_CASE("synchronized track ramps keep the applied sum at or below unity")
{
    using audio::detail::Mixer;
    constexpr Format stereo{22050, 2};
    constexpr std::array<int16_t, 10> samples{32766, -32767, 32766, -32767, 32766,
                                              -32767, 32766, -32767, 32766, -32767};
    Mixer mixer;
    Mixer::Ramp master;
    master.reset({});
    mixer.clear(samples.size());
    const std::array<std::array<uint16_t, 2>, 3> levels{{{6, 500}, {6, 101}, {988, 399}}};
    for (const auto &level : levels)
    {
        Mixer::Ramp track;
        track.reset({level[0]});
        track.retarget({level[1]}, 5);
        mixer.add({stereo, samples}, track);
    }
    std::array<int16_t, samples.size()> output{};
    mixer.output({stereo, output}, master);
    for (size_t index = 0; index < samples.size(); index += 2)
    {
        CHECK(output[index] <= samples[index]);
        CHECK(output[index + 1] >= samples[index + 1]);
    }
    CHECK(output[8] == samples[8]);
    CHECK(output[9] == samples[9]);
}

TEST_CASE(
    "sink partial acceptance, pause, reentrant control and failure preserve committed counts")
{
    Fixture f;
    const auto owner = f.client();
    f.sink->limit = 1;
    const auto key = f.start(owner);
    f.tick();
    f.tick();
    CHECK(f.domain.route_status().accepted_frames == 1);
    CHECK(f.status(key).submitted_frames == 1);
    f.sink->limit = 0;
    f.tick();
    CHECK(f.status(key).submitted_frames == 1);
    CHECK(f.service.pause(key, owner) == Error::None);
    f.sink->limit = 1;
    f.tick();
    CHECK(f.status(key).state == State::Paused);
    CHECK(f.status(key).submitted_frames == 1);
    CHECK(f.service.resume(key, owner) == Error::None);
    f.sink->during_write = [&] { CHECK(f.service.stop(key, owner) == Error::None); };
    f.tick();
    f.sink->during_write = {};
    CHECK(f.domain.route_status().accepted_frames == 2);
    CHECK(f.status(key).terminal == Terminal::Stopped);
    CHECK(f.status(key).submitted_frames == 2);

    const auto prior_epoch = f.domain.route_status().epoch;
    const auto next = f.start(owner, {"second", 0, {}, StreamUse::Finite});
    f.sink->fail_write = true;
    f.tick();
    f.tick();
    f.tick();
    CHECK(f.domain.route_status().epoch == prior_epoch + 1);
    CHECK(f.domain.route_status().accepted_frames == 1);
    CHECK(f.sink->last_sample == 21);
    CHECK(f.status(next).terminal == Terminal::Failed);
    CHECK(f.status(next).error == Error::Output);
    CHECK(f.status(next).submitted_frames == 1);
}

TEST_CASE("paused full queues cancel and failed sink close remains owned until quiet")
{
    Fixture f;
    const auto owner = f.client();
    const auto key = f.start(owner);
    f.sink->limit = 0;
    f.tick();
    f.tick();
    CHECK(f.service.pause(key, owner) == Error::None);
    f.sink->close_result = SinkClose::Failure;
    CHECK(f.domain.request_shutdown(f.admin) == Error::None);
    f.tick();
    CHECK(f.status(key).terminal == Terminal::Shutdown);
    CHECK(f.runtime->allocations == 0);
    CHECK(f.domain.shutdown() == Shutdown::Quarantined);
    f.sink->close_result = SinkClose::Quiet;
    f.tick();
    CHECK(f.domain.shutdown() == Shutdown::Complete);
}

TEST_CASE("a pending route close fences new writes until the next epoch")
{
    Fixture f;
    const auto owner = f.client();
    const auto old = f.start(owner);
    f.tick();
    f.sink->close_result = SinkClose::Pending;
    CHECK(f.service.stop(old, owner) == Error::None);
    f.tick();
    const auto announced = f.start(owner);
    const auto epoch = f.domain.route_status().epoch;
    f.tick();
    CHECK(f.status(announced).state == State::Accepted);
    CHECK(f.runtime->launches == 1);
    f.sink->close_result = SinkClose::Quiet;
    f.tick();
    CHECK(f.domain.route_status().epoch == epoch + 1);
    CHECK(f.runtime->launches == 2);
}
TEST_CASE("stale completion after slot reuse cannot reap the new invocation")
{
    Fixture f;
    const auto owner = f.client();
    const auto old = f.start(owner);
    f.tick();
    const auto obsolete = f.runtime->invocations[0];
    const auto next = f.service.replace(old, owner, {});
    REQUIRE(next.error == Error::None);
    f.tick();
    REQUIRE(f.runtime->invocations[0] != obsolete);
    f.runtime->completion[0] = obsolete;
    f.domain.pump();
    CHECK(f.runtime->allocations == 1);
    CHECK(f.status(next.key).state == State::Opening);
    f.tick();
    CHECK(f.status(next.key).state == State::Ready);
}

TEST_CASE("standing control allocation and budget failures are observable before admission")
{
    ManualRuntime::Lifecycle lifecycle;
    auto runtime = std::make_unique<ManualRuntime>();
    runtime->fail_alloc = true;
    runtime->lifecycle = &lifecycle;
    Domain allocation(1, config(1), {sources, codecs, producers}, std::move(runtime),
                      std::make_unique<ManualClock>(), std::make_unique<FakeSink>());
    CHECK(allocation.initialization() == Error::Allocation);
    CHECK(lifecycle.starts == 0);
    CHECK(lifecycle.destructions == 1);

    auto budget = config(1);
    --budget.standing_internal_budget;
    runtime = std::make_unique<ManualRuntime>();
    runtime->lifecycle = &lifecycle;
    Domain exhausted(2, budget, {sources, codecs, producers}, std::move(runtime),
                     std::make_unique<ManualClock>(), std::make_unique<FakeSink>());
    CHECK(exhausted.initialization() == Error::Capacity);
    CHECK(lifecycle.starts == 0);
    CHECK(lifecycle.destructions == 2);

    runtime = std::make_unique<ManualRuntime>();
    runtime->lifecycle = &lifecycle;
    runtime->start_error = Error::Worker;
    Domain startup(3, config(1), {sources, codecs, producers}, std::move(runtime),
                   std::make_unique<ManualClock>(), std::make_unique<FakeSink>());
    CHECK(startup.initialization() == Error::Worker);
    CHECK(lifecycle.starts == 1);
    CHECK(lifecycle.control_releases == 1);
    CHECK(lifecycle.destructions == 3);
}

TEST_CASE("split control charges both regions and unwinds partial initialization")
{
    ManualRuntime::Lifecycle lifecycle;
    auto limits = config(1);
    auto runtime = std::make_unique<ManualRuntime>();
    runtime->split_control = true;
    runtime->lifecycle = &lifecycle;
    const auto memory = Domain::control_memory(*runtime);
    REQUIRE(memory.internal > 0);
    REQUIRE(memory.psram > 0);
    limits.standing_internal_budget = runtime->standing_internal_bytes() + memory.internal;
    limits.standing_psram_budget = memory.psram - 1;
    Domain exhausted(1, limits, {sources, codecs, producers}, std::move(runtime),
                     std::make_unique<ManualClock>(), std::make_unique<FakeSink>());
    CHECK(exhausted.initialization() == Error::Capacity);
    CHECK(lifecycle.control_releases == 0);

    limits.standing_psram_budget = memory.psram;
    runtime = std::make_unique<ManualRuntime>();
    runtime->split_control = true;
    runtime->fail_external = true;
    runtime->lifecycle = &lifecycle;
    Domain failed(2, limits, {sources, codecs, producers}, std::move(runtime),
                  std::make_unique<ManualClock>(), std::make_unique<FakeSink>());
    CHECK(failed.initialization() == Error::Allocation);
    CHECK(lifecycle.starts == 0);
    CHECK(lifecycle.control_releases == 1);

    runtime = std::make_unique<ManualRuntime>();
    runtime->split_control = true;
    runtime->lifecycle = &lifecycle;
    {
        Domain ready(3, limits, {sources, codecs, producers}, std::move(runtime),
                     std::make_unique<ManualClock>(), std::make_unique<FakeSink>());
        REQUIRE(ready.initialization() == Error::None);
        CHECK(ready.usage().standing_internal_bytes == limits.standing_internal_budget);
    }
    CHECK(lifecycle.starts == 1);
    CHECK(lifecycle.control_releases == 3);
}

TEST_CASE("a decoder allocation failure closes the already opened source")
{
    Fixture f;
    const auto owner = f.client();
    const auto key = f.start(owner, {"fake:recover", 0, 1, StreamUse::Finite});
    f.tick();
    CHECK(f.calls.source_opened);
    CHECK(f.status(key).error == Error::Allocation);
    CHECK(f.domain.usage().media.resources.decoders == 0);
    REQUIRE(f.calls.size == 1);
    CHECK(f.calls.destruction[0] == 's');
}

TEST_CASE("PCM producer completion carries no invented transport evidence")
{
    Fixture f;
    const auto key = f.start(f.client(), {"finite", 0, {}, StreamUse::Finite});
    for (int i = 0; i < 4; ++i)
        f.tick();
    CHECK(f.status(key).terminal == Terminal::Completed);
    CHECK_FALSE(f.status(key).evidence.has_value());
    CHECK(f.status(key).submitted_frames == 4);
}

TEST_CASE("expired sink backpressure fails output and still retires the worker safely")
{
    Fixture f;
    f.sink->limit = 0;
    const auto key = f.start(f.client());
    f.tick();
    f.tick();
    const auto writes = f.sink->writes;
    f.clock->time += 41;
    f.sink->limit = 1;
    f.tick();
    f.tick();
    CHECK(f.sink->writes == writes);
    CHECK(f.domain.route_status().accepted_frames == 0);
    CHECK(f.status(key).terminal == Terminal::Failed);
    CHECK(f.status(key).error == Error::Timeout);
    CHECK(f.status(key).submitted_frames == 0);
    CHECK(f.runtime->allocations == 0);
}

TEST_CASE("late sink open closes the route without starting a job")
{
    Fixture f;
    f.sink->during_open = [&] { f.clock->time += 41; };
    const auto key = f.start(f.client());
    f.tick();
    CHECK(f.status(key).terminal == Terminal::Failed);
    CHECK(f.status(key).error == Error::Timeout);
    CHECK(f.domain.route_status().epoch == 0);
    CHECK(f.runtime->launches == 0);
    CHECK(f.sink->closes == 1);
}

TEST_CASE("an in-flight sink write preserves its accepted prefix on deadline expiry")
{
    Fixture f;
    f.sink->limit = 1;
    f.sink->during_write = [&] { f.clock->time += 41; };
    const auto key = f.start(f.client());
    f.tick();
    f.tick();
    f.tick();
    CHECK(f.status(key).terminal == Terminal::Failed);
    CHECK(f.status(key).error == Error::Timeout);
    CHECK(f.status(key).submitted_frames == 1);
    CHECK(f.domain.route_status().accepted_frames == 1);
}

TEST_CASE("quarantine remains charged when its old public result is evicted")
{
    Fixture f;
    const auto owner = f.client();
    const auto old = f.start(owner);
    f.tick();
    auto latest = old;
    for (int i = 0; i < 4; ++i)
    {
        const auto next = f.service.replace(latest, owner, {});
        REQUIRE(next.error == Error::None);
        latest = next.key;
    }
    f.runtime->hold_reap = true;
    f.clock->time += 31;
    f.tick();
    CHECK(f.service.status(old, owner).observation == Observation::Evicted);
    CHECK(f.status(latest).terminal == Terminal::RetirementDeadline);
    CHECK(f.runtime->allocations == 1);
    CHECK(f.domain.usage().media.sessions == 1);
    CHECK(f.service.play(owner, {}).error == Error::Busy);
    f.runtime->hold_reap = false;
    f.tick();
    CHECK(f.service.status(old, owner).observation == Observation::Evicted);
    CHECK(f.domain.usage().media.sessions == 0);
    CHECK(f.runtime->allocations == 0);
}

TEST_CASE("instance identity invalidates handles when the domain address is reused")
{
    std::optional<Fixture> slot;
    slot.emplace(1, 10);
    const auto stale_client = slot->client();
    const auto stale_admin = slot->admin;
    slot.reset();
    slot.emplace(1, 11);
    const auto fresh_client = slot->client();
    CHECK(stale_client != fresh_client);
    CHECK(slot->domain.request_shutdown(stale_admin) == Error::Unauthorized);
    CHECK(slot->service.play(stale_client, {}).error == Error::Unauthorized);
    CHECK(slot->service.play(fresh_client, {}).error == Error::None);
}

TEST_CASE("fault arriving after the coordinator snapshot preserves the sink's proven prefix")
{
    Fixture test;
    test.sink->quality = PresentationQuality::Exact;
    const auto key = test.start(test.client());
    test.tick();
    test.tick();
    const auto prefix = test.service.fence(key, key.client);
    REQUIRE(prefix);
    test.elapse_block();
    test.tick();
    const auto tail = test.service.fence(key, key.client);
    REQUIRE(tail);
    REQUIRE(tail->frame_end > prefix->frame_end);
    bool injected = false;
    test.sink->after_observation = [&] {
        if (injected)
            return;
        injected = true;
        test.sink->observation = {PresentationQuality::Exact, tail->frame_end, prefix->frame_end};
        test.sink->fault_error = Error::Output;
        test.sink->close_result = SinkClose::Discarded;
    };
    test.domain.pump();
    CHECK(test.service.poll(*prefix, key.client, FenceRequirement::Exact) == FenceResult::Presented);
    CHECK(test.service.poll(*tail, key.client, FenceRequirement::Exact) == FenceResult::OutputError);
    CHECK(test.domain.route_status().presentation.presented_end == prefix->frame_end);
}

TEST_CASE("a DMA fault first seen during close is an output fault")
{
    Fixture test;
    test.sink->quality = PresentationQuality::Estimated;
    const auto key = test.start(test.client());
    test.tick();
    test.tick();
    const auto tail = test.service.fence(key, key.client);
    REQUIRE(tail);
    REQUIRE(test.service.stop(key, key.client) == Error::None);
    test.sink->during_close = [&] {
        test.sink->fault_error = Error::Output;
        test.sink->close_result = SinkClose::Discarded;
    };
    test.tick();
    CHECK(test.service.poll(*tail, key.client, FenceRequirement::AllowEstimate) == FenceResult::OutputError);
    CHECK(test.domain.route_status().error == Error::Output);
}

TEST_CASE("an in-flight write fault accounts its accepted prefix before sampling the device")
{
    auto settings = config(1);
    settings.sink_timeout = 2000;
    Fixture test(settings, producers);
    test.sink->quality = PresentationQuality::Exact;
    const auto key = test.start(test.client());
    test.tick();
    test.tick();
    const auto first = test.service.fence(key, key.client);
    REQUIRE(first);
    test.sink->limit = 1;
    test.sink->during_write = [&]
    {
        test.sink->fail_write = true;
        test.sink->fault_error = Error::Output;
        test.sink->observation = {PresentationQuality::Exact, first->frame_end + 1, first->frame_end};
        test.sink->close_result = SinkClose::Discarded;
    };
    test.elapse_block();
    test.runtime->step_all();
    test.domain.pump();
    const auto tail = test.service.fence(key, key.client);
    REQUIRE(tail);
    CHECK(tail->frame_end == first->frame_end + 1);
    CHECK(test.domain.route_status().presentation.device_end == tail->frame_end);
    CHECK(test.service.poll(*first, key.client, FenceRequirement::Exact) == FenceResult::Presented);
    CHECK(test.service.poll(*tail, key.client, FenceRequirement::Exact) == FenceResult::OutputError);
}

TEST_CASE("administrative close publishes progress established during close")
{
    Fixture test;
    test.sink->quality = PresentationQuality::Exact;
    const auto key = test.start(test.client());
    test.tick();
    test.tick();
    const auto fence = test.service.fence(key, key.client);
    REQUIRE(fence);
    test.sink->during_close = [&]
    {
        test.sink->observation = {PresentationQuality::Exact, fence->frame_end, fence->frame_end};
    };
    REQUIRE(test.domain.discard_output(test.admin) == Error::None);
    test.tick();
    CHECK(test.service.poll(*fence, key.client, FenceRequirement::Exact) == FenceResult::Presented);
    CHECK(test.domain.route_status().error == Error::None);
}

TEST_CASE("a close timeout preserves later trustworthy physical presentation")
{
    Fixture test;
    test.sink->quality = PresentationQuality::Exact;
    const auto key = test.start(test.client());
    test.tick();
    test.tick();
    const auto fence = test.service.fence(key, key.client);
    REQUIRE(fence);
    REQUIRE(test.service.stop(key, key.client) == Error::None);
    test.sink->close_result = SinkClose::Pending;
    test.tick();
    test.clock->time += test.settings.sink_timeout;
    test.domain.pump();
    CHECK(test.domain.route_status().error == Error::Timeout);
    CHECK(test.service.poll(*fence, key.client, FenceRequirement::Exact) == FenceResult::Pending);

    ++test.clock->time;
    test.sink->observation = {PresentationQuality::Exact, fence->frame_end, fence->frame_end,
                              PresentationWindow{test.clock->now(), test.clock->now()}};
    test.sink->close_result = SinkClose::TimedOut;
    test.domain.pump();
    CHECK(test.domain.route_status().error == Error::Timeout);
    CHECK(test.service.poll(*fence, key.client, FenceRequirement::Exact) == FenceResult::Presented);
}

TEST_CASE("an authorized discard waits for callback quiescence without poisoning the next epoch")
{
    Fixture test;
    test.sink->quality = PresentationQuality::Exact;
    const auto key = test.start(test.client());
    test.tick();
    test.tick();
    const auto fence = test.service.fence(key, key.client);
    REQUIRE(fence);
    test.sink->immediate_discard = false;
    test.sink->close_result = SinkClose::Pending;
    REQUIRE(test.domain.discard_output(test.admin) == Error::None);
    test.tick();
    test.clock->time += test.settings.sink_timeout;
    test.domain.pump();
    CHECK(test.domain.route_status().error == Error::None);
    CHECK(test.service.play(key.client, {"first"}).error == Error::Busy);

    test.sink->close_result = SinkClose::Discarded;
    test.domain.pump();
    CHECK(test.service.poll(*fence, key.client, FenceRequirement::Exact) == FenceResult::Invalidated);
    const auto successor = test.start(key.client);
    test.tick();
    CHECK(test.status(successor).state != State::Terminal);
    CHECK(test.domain.route_status().epoch == fence->epoch + 1);
    CHECK(test.domain.route_status().error == Error::None);
}

TEST_CASE("late presentation cannot satisfy an expired wait")
{
    Fixture test;
    test.sink->quality = PresentationQuality::Exact;
    const auto key = test.start(test.client());
    test.tick();
    test.tick();
    const auto tail = test.service.fence(key, key.client);
    REQUIRE(tail);
    const Tick deadline = test.clock->now() + 5;
    test.clock->time = deadline + 1;
    test.sink->observation = {PresentationQuality::Exact, tail->frame_end, tail->frame_end,
                              PresentationWindow{test.clock->now(), test.clock->now()}};
    test.domain.pump();
    const std::atomic<bool> cancel{false};
    CHECK(test.service.poll(*tail, key.client, FenceRequirement::Exact) == FenceResult::Presented);
    CHECK(test.service.wait(*tail, key.client, FenceRequirement::Exact, {*test.clock, cancel, deadline}) ==
          FenceResult::TimedOut);
}

TEST_CASE("fence wait uses evidence bounds and cancellation takes precedence")
{
    auto settings = config(1);
    settings.sink_timeout = 2000;
    Fixture test(settings, producers);
    test.sink->quality = PresentationQuality::Estimated;
    const auto key = test.start(test.client());
    test.tick();
    test.tick();
    const auto fence = test.service.fence(key, key.client);
    REQUIRE(fence);
    constexpr Tick deadline = 10;
    PresentationWindow window{5, 9};
    Tick observed_at = 11;
    auto expected = FenceResult::Presented;
    SUBCASE("confirmed before the deadline and observed later") {}
    SUBCASE("confirmed at the deadline") { window.latest = deadline; }
    SUBCASE("confirmed after the deadline")
    {
        window = {11, 12};
        observed_at = 12;
        expected = FenceResult::TimedOut;
    }
    SUBCASE("estimate overlaps the deadline")
    {
        window.latest = 11;
        expected = FenceResult::TimedOut;
    }
    test.clock->time = observed_at;
    test.sink->observation = {PresentationQuality::Estimated, fence->frame_end, fence->frame_end,
                             window};
    test.domain.pump();
    std::atomic<bool> cancel{false};
    CHECK(test.service.poll(*fence, key.client, FenceRequirement::AllowEstimate) == FenceResult::Presented);
    CHECK(test.service.wait(*fence, key.client, FenceRequirement::AllowEstimate,
                            {*test.clock, cancel, deadline}) == expected);

    class CancellationClock final : public Clock
    {
    public:
        explicit CancellationClock(std::atomic<bool> &cancel) : _cancel(cancel) {}
        Tick now() const noexcept override
        {
            _cancel.store(true);
            return 5;
        }

    private:
        std::atomic<bool> &_cancel;
    } cancelling_clock(cancel);
    CHECK(test.service.wait(*fence, key.client, FenceRequirement::AllowEstimate,
                            {cancelling_clock, cancel, deadline}) == FenceResult::Cancelled);
}

TEST_CASE("a short failed generation can drain below the sink prime watermark")
{
    auto settings = config(2);
    settings.sink_timeout = 2000;
    Fixture test(settings, producers);
    test.sink->quality = PresentationQuality::Estimated;
    const auto other = test.start(test.client());
    REQUIRE(test.service.pause(other, other.client) == Error::None);
    const auto key = test.start(test.client(), {"fake:convert-truncated", 0, 0});
    for (size_t count = 0; count < 6; ++count)
    {
        test.tick();
        test.elapse_block();
    }
    const auto status = test.status(key);
    REQUIRE(status.terminal == Terminal::Failed);
    REQUIRE(status.submitted_frames > 0);
    REQUIRE(status.submitted_frames < 512);
    CHECK(status.presentation.tail == FenceResult::Pending);
    CHECK(test.sink->closes == 0);
    CHECK(test.sink->primes > 0);
}

TEST_CASE("full contribution ledger coalesces, primes, detects stalls and honors discard")
{
    auto settings = config(2);
    settings.block_frames = 1;
    settings.prebuffer = 1;
    settings.read_timeout = 1000000;
    settings.retire_timeout = 1000000;
    settings.sink_timeout = 2000;
    constexpr std::array<int16_t, 2048> samples{};
    ChunkedInput alternating{pcm, samples, 1, 0};
    const std::array adapters{producers.front(), chunked_pcm(alternating)};
    Fixture test(settings, adapters);
    test.sink->quality = PresentationQuality::Estimated;
    test.sink->limit = 1;
    const auto media = test.start(test.client());
    const auto overlay = test.start(test.client(), {"alternating", 1});
    test.tick();
    for (size_t frame = 0; frame < 80 && test.domain.route_status().accepted_frames < 64; ++frame)
    {
        if (frame % 2)
            ++alternating.available;
        test.tick();
        test.elapse_block();
    }
    const auto route = test.domain.route_status();
    INFO("frames at saturation=", route.accepted_frames, ", overlay=", test.status(overlay).submitted_frames);
    REQUIRE(route.accepted_frames == 64);
    REQUIRE(test.sink->primes == 0);
    REQUIRE(test.status(overlay).submitted_frames > 20);
    REQUIRE(test.status(media).submitted_frames > 45);
    for (size_t frame = 0; frame < 3; ++frame)
    {
        ++alternating.available;
        test.tick();
        test.elapse_block();
    }
    REQUIRE(test.domain.route_status().accepted_frames > 64);
    for (size_t step = 0; step < 4 && !test.sink->primes; ++step)
    {
        test.elapse_block();
        test.tick();
    }
    REQUIRE(test.sink->primes > 0);
    SUBCASE("steady device progress frees capacity for fragmented contributions")
    {
        const auto time = test.clock->now();
        test.sink->observation = {PresentationQuality::Estimated, 64, 64,
                                  PresentationWindow{time, time}};
        const auto accepted = test.domain.route_status().accepted_frames;
        test.elapse_block();
        test.tick();
        CHECK(test.domain.route_status().error == Error::None);
        CHECK(test.domain.route_status().accepted_frames > accepted);
    }
    SUBCASE("a genuinely stalled sink times out")
    {
        test.sink->close_result = SinkClose::TimedOut;
        test.clock->time += settings.sink_timeout;
        test.tick();
        CHECK(test.domain.route_status().error == Error::Timeout);
    }
    SUBCASE("administrator discards before the next pump")
    {
        REQUIRE(test.domain.discard_output(test.admin) == Error::None);
        test.clock->time += settings.sink_timeout;
        test.tick();
        CHECK(test.domain.route_status().error == Error::None);
        CHECK(test.domain.route_status().unresolved == FenceResult::Invalidated);
        const auto next = test.start(media.client);
        test.tick();
        CHECK(next.generation > media.generation);
        CHECK(test.domain.route_status().epoch == route.epoch + 1);
    }
}

TEST_CASE("fragmented one-frame commits start the Classic DAC at ledger pressure and then resume")
{
    class Driver final : public ClassicDacDriver
    {
    public:
        Error start(ClassicDacSink &, uint32_t requested, uint32_t &effective) noexcept override
        {
            effective = requested;
            return Error::None;
        }
        Error stop() noexcept override { return Error::None; }
    };
    auto settings = config(2);
    settings.output = {32000, 1};
    settings.block_frames = 1;
    settings.prebuffer = 1;
    settings.sink_timeout = 100000;
    settings.startup_timeout = settings.read_timeout = 1000000;
    constexpr std::array<int16_t, 1024> samples{};
    const ChunkedInput continuous{settings.output, samples, 1, samples.size()};
    ChunkedInput alternating{settings.output, samples, 1, 0};
    const std::array adapters{chunked_pcm(continuous), chunked_pcm(alternating)};
    Fixture test(settings, adapters);
    auto device = std::make_unique<ClassicDacSink>(std::make_unique<Driver>());
    auto &dac = *device;
    test.sink->device = std::move(device);
    const auto media = test.start(test.client());
    const auto overlay = test.start(test.client(), {"alternating", 1});
    test.domain.pump();
    test.runtime->step_all();
    for (size_t frame = 0; frame < 72 && !test.sink->primes; ++frame)
    {
        test.clock->time = 1 + (frame * 125 + 3) / 4;
        if (frame % 2 == 0)
            ++alternating.available;
        test.runtime->step_all();
        test.domain.pump();
    }
    CHECK(ClassicDacSink::priming_frames == 512);
    REQUIRE(test.domain.route_status().accepted_frames == 64);
    CHECK(test.status(overlay).submitted_frames == 32);
    REQUIRE(test.sink->primes == 1);
    CHECK(dac.presentation().device_end == 0);

    std::array<std::array<uint16_t, ClassicDacSink::descriptor_frames>,
               ClassicDacSink::descriptors> descriptors{};
    for (size_t index = 0; index < 9; ++index)
    {
        test.clock->time += 4000;
        auto &descriptor = descriptors[index % descriptors.size()];
        CHECK(dac.refill(descriptor.data(), descriptor.size(), test.clock->now()) == DacFault::None);
    }
    REQUIRE(dac.presentation().presented_end == 64);
    test.tick();
    CHECK(test.domain.route_status().error == Error::None);
    CHECK(test.domain.route_status().accepted_frames > 64);
    CHECK(test.status(media).presentation.presented_frames == 64);
    CHECK(test.status(overlay).presentation.presented_frames == 32);
}

TEST_CASE("retirement cleanup refreshes the terminal FIFO counters")
{
    auto settings = config(1);
    settings.retire_timeout = 1000;
    Fixture test(settings, producers);
    const auto key = test.start(test.client());
    test.sink->limit = 1;
    test.tick();
    test.tick();
    REQUIRE(test.status(key).queued_frames == 3);
    auto current = key;
    bool evicted = false;
    SUBCASE("current terminal") { REQUIRE(test.service.stop(key, key.client) == Error::None); }
    SUBCASE("retained or evicted predecessor")
    {
        size_t replacements = 1;
        SUBCASE("retained") {}
        SUBCASE("evicted")
        {
            replacements = 4;
            evicted = true;
        }
        for (size_t index = 0; index < replacements; ++index)
        {
            const auto next = test.service.replace(current, current.client, {"second"});
            REQUIRE(next.error == Error::None);
            current = next.key;
        }
    }
    test.runtime->hold_reap = true;
    test.clock->time += settings.retire_timeout;
    test.tick();
    if (!evicted)
        REQUIRE(test.status(key).cleanup == Cleanup::Quarantined);
    test.runtime->hold_reap = false;
    test.tick();
    CHECK(test.runtime->allocations == 0);
    if (evicted)
        CHECK(test.service.status(key, key.client).observation == Observation::Evicted);
    else
    {
        CHECK(test.status(key).cleanup == Cleanup::Released);
        CHECK(test.status(key).queued_frames == 0);
        CHECK(test.status(key).terminal == Terminal::RetirementDeadline);
    }
    if (current != key)
        CHECK(test.status(current).submitted_frames == 0);
}

TEST_CASE("an estimated presentation needs a bounded timestamp observation")
{
    Fixture test;
    test.sink->quality = PresentationQuality::Estimated;
    const auto key = test.start(test.client());
    test.tick();
    test.tick();
    const auto tail = test.service.fence(key, key.client);
    REQUIRE(tail);
    test.clock->time = 12;
    SinkPresentation malformed{PresentationQuality::Estimated, tail->frame_end, tail->frame_end};
    SUBCASE("missing window") {}
    SUBCASE("reversed window") { malformed.time = PresentationWindow{9, 8}; }
    SUBCASE("future upper bound") { malformed.time = PresentationWindow{10, 13}; }
    SUBCASE("window attached to zero presented frames")
    {
        malformed.presented_end = 0;
        malformed.time = PresentationWindow{1, 10};
    }
    SUBCASE("presented beyond hardware staging")
    {
        malformed.device_end = tail->frame_end - 1;
        malformed.time = PresentationWindow{2, 8};
    }
    SUBCASE("regressing upper bound")
    {
        REQUIRE(tail->frame_end > 1);
        test.sink->observation = {PresentationQuality::Estimated, tail->frame_end, 1,
                                  PresentationWindow{5, 10}};
        test.domain.pump();
        CHECK(test.domain.route_status().presentation.presented_end == 1);
        malformed.time = PresentationWindow{5, 9};
    }
    test.sink->observation = malformed;
    test.domain.pump();
    CHECK(test.service.poll(*tail, key.client, FenceRequirement::AllowEstimate) == FenceResult::OutputError);
}

TEST_CASE("a zero-based timestamp window is distinct from exact count-only evidence")
{
    Fixture test;
    test.clock->time = 0;
    auto requirement = FenceRequirement::AllowEstimate;
    test.sink->quality = PresentationQuality::Estimated;
    std::optional<PresentationWindow> window = PresentationWindow{0, 0};
    SUBCASE("time zero is a valid window") {}
    SUBCASE("exact frame evidence without a timestamp")
    {
        test.sink->quality = PresentationQuality::Exact;
        requirement = FenceRequirement::Exact;
        window.reset();
    }
    const auto key = test.start(test.client());
    test.tick();
    test.tick();
    const auto fence = test.service.fence(key, key.client);
    REQUIRE(fence);
    test.sink->observation = {test.sink->quality, fence->frame_end, fence->frame_end, window};
    test.domain.pump();
    CHECK(test.status(key).presentation.time == window);
    CHECK(test.service.poll(*fence, key.client, requirement) == FenceResult::Presented);
}

TEST_CASE("an evicted generation cannot inherit a newer generation's fence")
{
    auto settings = config(1);
    settings.retire_timeout = 2000;
    settings.sink_timeout = 2000;
    settings.startup_timeout = 1000000;
    settings.read_timeout = 1000000;
    Fixture test(settings, producers);
    test.sink->quality = PresentationQuality::Exact;
    auto key = test.start(test.client());
    test.tick();
    test.tick();
    const auto first = test.service.fence(key, key.client);
    REQUIRE(first);
    for (size_t generation = 0; generation < 3; ++generation)
    {
        const auto next = test.service.replace(key, key.client, {"second"});
        REQUIRE(next.error == Error::None);
        key = next.key;
        for (size_t step = 0; step < 6 && !test.service.fence(key, key.client); ++step)
        {
            test.elapse_block();
            test.tick();
        }
        REQUIRE(test.service.fence(key, key.client));
        CHECK(test.status(key).presentation.tail == FenceResult::Pending);
    }
    CHECK(test.service.status(first->key, key.client).observation == Observation::Evicted);
    const auto latest = test.service.fence(key, key.client);
    REQUIRE(latest);
    REQUIRE(latest->frame_end > first->frame_end);
    test.sink->observation = {PresentationQuality::Exact, latest->frame_end, latest->frame_end};
    test.domain.pump();
    CHECK(test.service.poll(*first, key.client, FenceRequirement::Exact) == FenceResult::Unavailable);
    CHECK(test.service.poll(*latest, key.client, FenceRequirement::Exact) == FenceResult::Presented);
    CHECK(test.status(key).presentation.presented_frames == test.status(key).submitted_frames);
}

TEST_CASE("a seekable active generation can seek while its presentation drains")
{
    const std::array<int16_t, 4> samples{};
    const PcmMemory memory{pcm, samples};
    const std::array adapters{memory_pcm_producer(memory)};
    auto settings = config(2);
    settings.media.resources.workers = 1;
    settings.sink_timeout = 2000;
    Fixture test(settings, adapters);
    test.sink->quality = PresentationQuality::Exact;
    const auto key = test.start(test.client());
    for (size_t index = 0; index < 5; ++index)
        test.tick();
    const auto status = test.status(key);
    REQUIRE(status.presentation.tail == FenceResult::Pending);
    REQUIRE(status.cleanup == Cleanup::Released);
    REQUIRE(status.seek == SeekCapability::RandomAccess);
    REQUIRE_FALSE(status.terminal.has_value());
    const auto fence = test.service.fence(key, key.client);
    REQUIRE(fence);
    CHECK(test.service.pause(key, key.client) == Error::None);
    CHECK(test.service.set_gain(key, key.client, {400}) == Error::None);
    SUBCASE("seeking retains the old fence, pause and gain")
    {
        const auto successor = test.service.seek(key, key.client, 2);
        REQUIRE(successor.error == Error::None);
        CHECK(test.status(key).terminal == Terminal::Seeked);
        test.tick();
        CHECK(test.status(successor.key).gain.permille == 400);
        CHECK(test.status(successor.key).native_start_frame == 2);
        CHECK(test.status(successor.key).state == State::Paused);
        const auto replacement = test.service.replace(successor.key, successor.key.client, {"new"});
        REQUIRE(replacement.error == Error::None);
        test.sink->observation = {PresentationQuality::Exact, fence->frame_end, fence->frame_end};
        test.domain.pump();
        CHECK(test.service.poll(*fence, key.client, FenceRequirement::Exact) == FenceResult::Presented);
        CHECK(test.status(replacement.key).presentation.presented_frames == 0);
    }
    SUBCASE("seek admission rechecks worker capacity")
    {
        const auto other = test.start(test.client());
        CHECK(test.service.seek(key, key.client, 0).error == Error::Capacity);
        CHECK_FALSE(test.status(key).terminal.has_value());
        CHECK(test.status(other).state == State::Accepted);
        CHECK(test.service.poll(*fence, key.client, FenceRequirement::Exact) == FenceResult::Pending);
    }
}

TEST_CASE("a failed reopen from a draining seek leaves the predecessor fence intact")
{
    auto settings = config(2);
    settings.sink_timeout = 2000;
    Fixture test(settings, producers);
    test.sink->quality = PresentationQuality::Exact;
    const auto key = test.start(test.client(), {"fake:reopen-failure", 0, 0});
    const auto other = test.start(test.client());
    for (size_t step = 0; step < 5; ++step)
        test.tick();
    const auto fence = test.service.fence(key, key.client);
    REQUIRE(fence);
    REQUIRE(test.status(key).cleanup == Cleanup::Released);
    const auto successor = test.service.seek(key, key.client, 0);
    REQUIRE(successor.error == Error::None);
    test.tick();
    CHECK(test.calls.source_opens == 2);
    CHECK(test.status(successor.key).terminal == Terminal::Failed);
    CHECK(test.status(successor.key).error == Error::Open);
    CHECK(test.status(key).terminal == Terminal::Seeked);
    CHECK(test.service.poll(*fence, key.client, FenceRequirement::Exact) == FenceResult::Pending);
    CHECK_FALSE(test.status(other).terminal.has_value());
}

TEST_CASE("an unrelated empty retirement preserves the sink's normal startup prime")
{
    Fixture test(2);
    test.sink->quality = PresentationQuality::Estimated;
    const auto media = test.start(test.client());
    const auto other = test.start(test.client());
    REQUIRE(test.service.pause(other, other.client) == Error::None);
    test.tick();
    test.tick();
    REQUIRE(test.status(media).submitted_frames > 0);
    REQUIRE(test.status(other).submitted_frames == 0);
    REQUIRE(test.sink->primes == 0);
    REQUIRE(test.service.stop(other, other.client) == Error::None);
    test.tick();
    CHECK(test.sink->primes == 0);
}

TEST_CASE("a fault after a finite tail is presented does not fail the completed generation")
{
    Fixture test;
    test.sink->quality = PresentationQuality::Exact;
    const auto key = test.start(test.client(), {"finite"});
    for (size_t step = 0; step < 5; ++step)
        test.tick();
    const auto fence = test.service.fence(key, key.client);
    REQUIRE(fence);
    REQUIRE(test.status(key).cleanup == Cleanup::Released);
    REQUIRE_FALSE(test.status(key).terminal.has_value());
    test.sink->observation = {PresentationQuality::Exact, fence->frame_end, fence->frame_end};
    test.sink->fault_error = Error::Output;
    test.domain.pump();
    CHECK(test.service.poll(*fence, key.client, FenceRequirement::Exact) == FenceResult::Presented);
    CHECK(test.status(key).terminal.value_or(Terminal::Stopped) == Terminal::Completed);
    CHECK(test.domain.route_status().error == Error::Output);
}

TEST_CASE("lane reuse keeps outstanding PCM separate from a new registration")
{
    auto settings = config(2);
    settings.retire_timeout = 2000;
    settings.sink_timeout = 2000;
    settings.startup_timeout = 1000000;
    settings.read_timeout = 1000000;
    Fixture test(settings, producers);
    test.sink->quality = PresentationQuality::Exact;
    const auto old = test.start(test.client());
    const auto partner = test.start(test.client());
    test.tick();
    test.tick();
    const auto before = test.service.fence(old, old.client);
    REQUIRE(before);
    REQUIRE(test.domain.revoke(test.admin, old.client) == Error::None);
    test.elapse_block();
    test.tick();
    const auto fresh = test.start(test.client());
    REQUIRE(fresh.generation == old.generation);
    for (size_t step = 0; step < 6 && !test.service.fence(fresh, fresh.client); ++step)
    {
        test.elapse_block();
        test.tick();
    }
    const auto next = test.service.fence(fresh, fresh.client);
    REQUIRE(next);
    REQUIRE(next->epoch == before->epoch);
    REQUIRE(next->frame_end > before->frame_end);
    test.sink->observation = {PresentationQuality::Exact, next->frame_end, before->frame_end};
    test.domain.pump();
    CHECK(test.status(fresh).presentation.presented_frames == 0);
    CHECK(test.status(partner).presentation.presented_frames > 0);
    CHECK(test.service.poll(*next, fresh.client, FenceRequirement::Exact) == FenceResult::Pending);
    CHECK(test.service.poll(*before, old.client, FenceRequirement::Exact) == FenceResult::Unavailable);
}

TEST_CASE("batched estimates keep an earlier session's lower bound conservative")
{
    auto settings = config(2);
    settings.sink_timeout = 2000;
    settings.read_timeout = 2000;
    Fixture test(settings, producers);
    test.sink->quality = PresentationQuality::Estimated;
    const auto media = test.start(test.client());
    const auto overlay = test.start(test.client(LaneClass::Speech), {"finite"});
    test.tick();
    test.tick();
    const auto tail = test.service.fence(overlay, overlay.client);
    REQUIRE(tail);
    REQUIRE(tail->frame_end >= 2);
    test.sink->observation = {PresentationQuality::Estimated, tail->frame_end, 1, PresentationWindow{2, 3}};
    test.clock->time = 3;
    test.domain.pump();
    for (size_t index = 0; index < 3; ++index)
    {
        test.elapse_block();
        test.tick();
    }
    const auto route = test.domain.route_status();
    REQUIRE(route.accepted_frames > tail->frame_end);
    test.sink->observation = {PresentationQuality::Estimated, route.accepted_frames,
                              route.accepted_frames, PresentationWindow{100, 110}};
    test.domain.pump();
    const auto short_position = test.status(overlay).presentation;
    CHECK(short_position.presented_end == tail->frame_end);
    CHECK(short_position.presented_frames == test.status(overlay).submitted_frames);
    REQUIRE(short_position.time);
    CHECK(short_position.time->earliest == 2);
    CHECK(short_position.time->latest == 110);
    CHECK(test.status(media).presentation.time->earliest == 100);
    CHECK(test.service.poll(*tail, overlay.client, FenceRequirement::Exact) == FenceResult::Unavailable);
    CHECK(test.service.poll(*tail, overlay.client, FenceRequirement::AllowEstimate) == FenceResult::Presented);
}


Config transport_config(uint32_t rate = 8000)
{
    auto settings = config(2);
    settings.output = {rate, 1};
    settings.block_frames = 1;
    settings.startup_timeout = settings.read_timeout = settings.sink_timeout = 1000000;
    return settings;
}

Lease hold_route(Fixture &test, Client owner, ReservationPolicy policy = ReservationPolicy::Exclusive)
{
    test.sink->quality = PresentationQuality::Exact;
    test.sink->timed_output = true;
    const auto reservation = test.domain.reserve_output(test.admin, owner, policy);
    REQUIRE(reservation.error == Error::None);
    test.domain.pump();
    REQUIRE(test.domain.transport_status(reservation.lease).reservation == ReservationState::Held);
    return reservation.lease;
}

void physical_slot(Fixture &test, Tick time, uint64_t slot)
{
    test.clock->time = time;
    test.sink->physical = {PresentationQuality::Exact, slot, time, slot, {time, time}, 1};
    test.tick();
}

TEST_CASE("externally timed spans prepare silently, preserve gaps and fence real PCM")
{
    constexpr std::array<int16_t, 8> samples{101, 202, 303, 404, 505, 606, 707, 808};
    const PcmMemory source{{8000, 1}, samples};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(), adapters);
    const auto owner = test.client();
    const auto other = test.client();
    const auto lease = hold_route(test, owner);
    CHECK(test.service.play(other, {"conflict"}).error == Error::Busy);
    const auto admission = test.domain.prepare_timed(lease, {"timed"});
    REQUIRE(admission.error == Error::None);
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    CHECK(test.sink->samples.empty());
    test.sink->timed_format_allowed = false;
    CHECK(test.domain.publish(lease, admission.key, {0, 2, 9000, 1000, epoch}) == Error::Unsupported);
    test.sink->timed_format_allowed = true;
    REQUIRE(test.domain.publish(lease, admission.key, {0, 2, 9000, 1000, epoch}) == Error::None);
    CHECK(test.domain.publish(lease, admission.key, {1, 3, 9250, 1250, epoch}) == Error::Invalid);
    CHECK(test.domain.publish(lease, admission.key, {2, 4, 9500, 1500, epoch + 1}) == Error::Stale);
    REQUIRE(test.domain.publish(lease, admission.key, {2, 4, 9500, 1500, epoch}) == Error::None);
    REQUIRE(test.domain.finish_timed(lease, admission.key) == Error::None);
    physical_slot(test, 875, 6);
    CHECK(test.sink->samples.empty());
    physical_slot(test, 1000, 7);
    physical_slot(test, 1125, 8);
    physical_slot(test, 1250, 9);
    physical_slot(test, 1375, 10);
    CHECK(test.sink->samples == std::vector<int16_t>{101, 202});
    CHECK(test.domain.transport_status(lease).transport_time == 9375);
    physical_slot(test, 1500, 11);
    physical_slot(test, 1625, 12);
    REQUIRE(test.sink->samples == std::vector<int16_t>{101, 202, 303, 404});
    const auto first_span = test.domain.timed_span_result(lease, admission.key, 9000);
    const auto second_span = test.domain.timed_span_result(lease, admission.key, 9500);
    REQUIRE(first_span.has_value());
    REQUIRE(first_span->fence.has_value());
    REQUIRE(second_span.has_value());
    REQUIRE(second_span->fence.has_value());
    CHECK(first_span->fence->frame_end == 2);
    CHECK(second_span->fence->frame_end == 4);
    const auto fence = test.service.fence(admission.key, owner);
    REQUIRE(fence);
    CHECK(test.service.poll(*fence, owner, FenceRequirement::Exact) == FenceResult::Pending);
    test.sink->observation = {PresentationQuality::Exact, 4, 4};
    physical_slot(test, 1750, 13);
    CHECK(test.service.poll(*fence, owner, FenceRequirement::Exact) == FenceResult::Presented);
    CHECK(test.status(admission.key).terminal == Terminal::Completed);
    CHECK(test.status(admission.key).skipped_frames == 0);
}

TEST_CASE("externally timed PCM resamples from an absolute native origin")
{
    constexpr std::array<int16_t, 4> samples{357, 357, 357, 357};
    const PcmMemory source{{8000, 1}, samples};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(16000), adapters);
    const auto owner = test.client();
    const auto lease = hold_route(test, owner);
    const auto started = test.domain.prepare_timed(lease, {"timed"}, 1);
    REQUIRE(started.error == Error::None);
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, started.key, {1, 2, 8000, 1000, epoch}) == Error::None);
    REQUIRE(test.domain.publish(lease, started.key, {2, 3, 8125, 1125, epoch}) == Error::None);
    REQUIRE(test.domain.finish_timed(lease, started.key) == Error::None);
    for (uint64_t slot = 0; slot < 4; ++slot)
        physical_slot(test, 1000 + (slot * 125) / 2, slot + 16);
    CHECK(test.sink->samples == std::vector<int16_t>{357, 357, 357, 357});
    CHECK(test.status(started.key).native_start_frame == 1);
    CHECK(test.status(started.key).submitted_frames == 4);
}

TEST_CASE("late narration skips elapsed PCM without crediting hardware padding")
{
    constexpr std::array<int16_t, 8> samples{1, 2, 3, 4, 5, 6, 7, 8};
    ChunkedInput input{{8000, 1}, samples, 1, 0};
    const std::array adapters{chunked_pcm(input)};
    Fixture test(transport_config(), adapters);
    const auto owner = test.client();
    const auto lease = hold_route(test, owner);
    const auto prepared = test.domain.prepare_timed(lease, {});
    REQUIRE(prepared.error == Error::None);
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, prepared.key, {0, 6, 0, 1000, epoch}) == Error::None);
    physical_slot(test, 1000, 8);
    physical_slot(test, 1125, 9);
    CHECK(test.domain.route_status().accepted_frames == 0);
    CHECK(test.domain.transport_status(lease).clock.elapsed_frames == 9);
    test.sink->stale_offer = true;
    input.available = input.samples.size();
    test.tick();
    test.tick();
    physical_slot(test, 1250, 10);
    CHECK(test.domain.route_status().accepted_frames == 0);
    test.sink->stale_offer = false;
    test.tick();
    REQUIRE(!test.sink->samples.empty());
    CHECK(test.sink->samples.front() == 3);
    CHECK(test.status(prepared.key).skipped_frames == 2);
    CHECK(test.status(prepared.key).presentation.presented_frames == 0);
    CHECK(test.domain.transport_status(lease).transport_time == 250);
    const auto submitted = test.domain.route_status().accepted_frames;
    REQUIRE(test.domain.finish_timed(lease, prepared.key) == Error::None);
    physical_slot(test, 2000, 16);
    const auto result = test.domain.timed_span_result(lease, prepared.key, 0);
    REQUIRE(result.has_value());
    REQUIRE(result->fence.has_value());
    CHECK(result->fence->frame_end == submitted);
    CHECK(result->submitted_frames == submitted);
    CHECK(result->skipped_frames == 6 - submitted);
    CHECK(test.domain.route_status().accepted_frames == submitted);
}

TEST_CASE("a reservation survives extended transport pause, sink idle and a fresh route epoch")
{
    constexpr std::array<int16_t, 6> samples{1, 2, 3, 4, 5, 6};
    const PcmMemory source{{8000, 1}, samples};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(), adapters);
    const auto owner = test.client();
    const auto contender = test.client();
    const auto lease = hold_route(test, owner);
    const auto started = test.domain.prepare_timed(lease, {});
    REQUIRE(started.error == Error::None);
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, started.key, {0, 4, 7000, 1000, epoch}) == Error::None);
    physical_slot(test, 1000, 8);
    const auto fence = test.service.fence(started.key, owner);
    REQUIRE(fence);
    REQUIRE(test.domain.pause_transport(lease, started.key, TransportStop::Discard) == Error::None);
    test.tick();
    test.clock->time += 100000000;
    test.tick();
    CHECK(test.domain.transport_status(lease).reservation == ReservationState::Held);
    CHECK(test.domain.transport_status(lease).route_epoch == 0);
    CHECK(test.domain.transport_status(lease).transport_time == 7000);
    CHECK(test.service.play(contender, {}).error == Error::Busy);
    CHECK(test.service.poll(*fence, owner, FenceRequirement::Exact) == FenceResult::Invalidated);
    const auto next = test.domain.prepare_timed(lease, {}, 1);
    REQUIRE(next.error == Error::None);
    test.sink->physical = {};
    test.tick();
    test.tick();
    const auto fresh_epoch = test.domain.transport_status(lease).route_epoch;
    CHECK(fresh_epoch == epoch + 1);
    CHECK(test.domain.publish(lease, started.key, {0, 4, 7000, 1000, epoch}) == Error::Stale);
    CHECK(test.domain.publish(lease, next.key, {1, 4, 7125, test.clock->now(), epoch}) == Error::Stale);
    REQUIRE(test.domain.publish(lease, next.key,
            {1, 4, 7125, test.clock->now(), fresh_epoch}) == Error::None);
    const auto next_time = test.clock->now();
    const auto previous_samples = test.sink->samples.size();
    physical_slot(test, next_time, 1);
    REQUIRE(test.sink->samples.size() == previous_samples + 2);
    CHECK(test.sink->samples[previous_samples] == 2);
    CHECK(test.sink->samples[previous_samples + 1] == 3);
    CHECK(test.domain.release_output(lease, TransportStop::Discard) == Error::None);
    test.tick();
    CHECK(test.domain.transport_status(lease).reservation == ReservationState::Invalid);
    CHECK(test.service.play(contender, {}).error == Error::None);
}

TEST_CASE("a pending reservation seals conflicts through quarantined retirement")
{
    Fixture test;
    const auto old = test.start(test.client());
    test.tick();
    test.tick();
    test.runtime->hold_reap = true;
    const auto owner = test.client();
    const auto reservation = test.domain.reserve_output(test.admin, owner, ReservationPolicy::Exclusive);
    REQUIRE(reservation.error == Error::None);
    CHECK(test.domain.prepare_timed(reservation.lease, {}).error == Error::Busy);
    CHECK(test.service.play(test.client(), {}).error == Error::Busy);
    test.clock->time += 40;
    test.tick();
    CHECK(test.domain.transport_status(reservation.lease).reservation == ReservationState::Pending);
    CHECK(test.status(old).cleanup == Cleanup::Quarantined);
    test.runtime->hold_reap = false;
    test.tick();
    CHECK(test.domain.transport_status(reservation.lease).reservation == ReservationState::Held);
    CHECK(test.domain.prepare_timed(reservation.lease, {}).error == Error::Unsupported);
}

TEST_CASE("reservation policy admits compatible speech and releases with an idle owner")
{
    Fixture test;
    const auto owner = test.client();
    const auto speech = test.client(LaneClass::Speech);
    const auto media = test.client();
    const auto lease = hold_route(test, owner, ReservationPolicy::AllowSpeech);
    CHECK(test.service.play(media, {}).error == Error::Busy);
    const auto voice = test.start(speech);
    CHECK(test.domain.release_output(lease, TransportStop::Discard) == Error::Busy);
    CHECK(test.domain.release_output(lease) == Error::None);
    test.tick();
    CHECK(test.domain.transport_status(lease).reservation == ReservationState::Invalid);
    CHECK_FALSE(test.status(voice).terminal);
    CHECK(test.service.play(media, {}).error == Error::None);
}

TEST_CASE("timed publication is bounded and a backwards physical clock fails the route")
{
    constexpr std::array<int16_t, 8> samples{};
    const PcmMemory source{{8000, 1}, samples};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(), adapters);
    const auto owner = test.client();
    const auto lease = hold_route(test, owner);
    const auto prepared = test.domain.prepare_timed(lease, {});
    REQUIRE(prepared.error == Error::None);
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    for (uint64_t index = 0; index < 4; ++index)
        REQUIRE(test.domain.publish(lease, prepared.key,
                {index, index + 1, index * 125, 1000 + index * 125, epoch}) == Error::None);
    CHECK(test.domain.publish(lease, prepared.key, {4, 5, 500, 1500, epoch}) == Error::Capacity);
    physical_slot(test, 1000, 8);
    REQUIRE(test.domain.publish(lease, prepared.key, {4, 5, 500, 1500, epoch}) == Error::None);
    physical_slot(test, 1125, 1);
    CHECK(test.domain.route_status().error == Error::Output);
    CHECK(test.domain.transport_status(lease).reservation == ReservationState::Held);
}

TEST_CASE("absolute span boundaries avoid cumulative rounding and reject overflowing anchors")
{
    using audio::detail::TimedSchedule;
    TimedSchedule schedule;
    schedule.route_epoch = 7;
    constexpr uint32_t rate = 44100;
    for (uint64_t frame = 0; frame < 10000; ++frame)
    {
        const auto tick = frame * ticks_per_second / rate;
        REQUIRE(schedule.append({frame, frame + 1, tick, tick + 200000, 7}, rate, rate) == Error::None);
        const auto &span = schedule.intervals[schedule.head];
        CHECK(span.begin == frame);
        CHECK(span.clock_frame == frame);
        schedule.head = (schedule.head + 1) % TimedSchedule::capacity;
        --schedule.count;
    }
    CHECK(schedule.append({10000, UINT64_MAX, 1000000, 1200000, 7}, rate, rate) == Error::Invalid);
}

TEST_CASE("a compatible overlay mixes on the timed clock without changing the transport")
{
    constexpr std::array<int16_t, 4> voice_pcm{100, 100, 100, 100};
    constexpr std::array<int16_t, 4> timed_pcm{200, 200, 200, 200};
    const PcmMemory narration{{8000, 1}, timed_pcm};
    const PcmMemory voice{{8000, 1}, voice_pcm};
    const std::array adapters{memory_pcm_producer(narration), memory_pcm_producer(voice)};
    Fixture test(transport_config(), adapters);
    const auto owner = test.client();
    const auto lease = hold_route(test, owner, ReservationPolicy::AllowSpeech);
    test.sink->quality = PresentationQuality::Estimated;
    const auto timed = test.domain.prepare_timed(lease, {});
    REQUIRE(timed.error == Error::None);
    const auto speech_client = test.client(LaneClass::Speech);
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, timed.key, {0, 4, 9000, 1000, epoch}) == Error::None);
    test.sink->limit = 0;
    const auto speech = test.start(speech_client, {"overlay", 1});
    test.tick();
    test.tick();
    // Supply a scheduled slot after both workers have prefilled.
    test.sink->limit = 1;
    test.sink->physical = {PresentationQuality::Estimated, 7, 1000, 8, {999, 1001}, 1};
    test.clock->time = 1000;
    test.domain.pump();
    REQUIRE(!test.sink->samples.empty());
    CHECK(test.sink->samples.front() == 300);
    CHECK(test.status(timed.key).submitted_frames == 1);
    CHECK(test.status(speech).submitted_frames >= 1);
    CHECK(test.domain.transport_status(lease).transport_time == 9000);
    const auto end = test.domain.route_status().accepted_frames;
    test.sink->stale_offer = true;
    test.sink->observation = {PresentationQuality::Estimated, end, end, PresentationWindow{999, 1000}};
    test.domain.pump();
    const auto fence = test.service.fence(timed.key, owner);
    REQUIRE(fence);
    CHECK(test.service.poll(*fence, owner, FenceRequirement::Exact) == FenceResult::Unavailable);
    CHECK(test.service.poll(*fence, owner, FenceRequirement::AllowEstimate) == FenceResult::Presented);
}

TEST_CASE("off-grid anchor starts at first eligible physical slot")
{
    const std::array<int16_t, 4> pcm{101, 202, 303, 404};
    const PcmMemory source{{8000, 1}, pcm};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(), adapters);
    const auto lease = hold_route(test, test.client());
    const auto gen = test.domain.prepare_timed(lease, {});
    REQUIRE(gen.error == Error::None);
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, gen.key, {0, 4, 0, 1001, epoch}) == Error::None);
    physical_slot(test, 1000, 8);
    REQUIRE(test.sink->samples.empty());
    physical_slot(test, 1125, 9);
    REQUIRE(!test.sink->samples.empty());
    CHECK(test.sink->samples.front() == 101);
    CHECK(test.status(gen.key).skipped_frames == 0);
}

TEST_CASE("contiguous 32 kHz source ranges resampled to 44.1 kHz")
{
    audio::detail::TimedSchedule schedule;
    schedule.route_epoch = 1;
    for (uint64_t frame = 0; frame != 100; ++frame)
    {
        const auto tick = frame * ticks_per_second / 32000;
        CAPTURE(frame);
        REQUIRE(schedule.append({frame, frame + 1, tick, tick + 1000, 1}, 32000, 44100) == Error::None);
        schedule.finish_front();
    }
}

TEST_CASE("exact-next-slot timestamp cannot run backwards")
{
    const std::array<int16_t, 5> pcm{11, 22, 33, 44, 55};
    const PcmMemory source{{8000, 1}, pcm};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(), adapters);
    const auto lease = hold_route(test, test.client());
    const auto gen = test.domain.prepare_timed(lease, {});
    REQUIRE(gen.error == Error::None);
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, gen.key, {0, 5, 0, 1000, epoch}) == Error::None);
    physical_slot(test, 1000, 8);
    REQUIRE(!test.sink->samples.empty());
    test.clock->time = 1125;
    test.sink->physical = {PresentationQuality::Exact, 11, 1125, 11, {999, 999}, 1};
    test.domain.pump();
    CHECK(test.domain.route_status().error == Error::Output);
    const auto clock = test.domain.transport_status(lease).clock;
    CHECK((clock.quality == PresentationQuality::Unknown || clock.next_time.earliest >= 1000));
}

TEST_CASE("pause racing a timed write accounts the accepted span prefix")
{
    const std::array<int16_t, 4> pcm{101, 202, 303, 404};
    const PcmMemory source{{8000, 1}, pcm};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(), adapters);
    const auto lease = hold_route(test, test.client());
    const auto gen = test.domain.prepare_timed(lease, {});
    REQUIRE(gen.error == Error::None);
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, gen.key, {0, 1, 2000, 1000, epoch}) == Error::None);
    test.sink->during_write = [&] { CHECK(test.domain.pause_transport(lease, gen.key, TransportStop::Drain) == Error::None); };
    physical_slot(test, 1000, 8);
    test.sink->during_write = {};
    REQUIRE(test.status(gen.key).submitted_frames == 1);
    const auto span = test.domain.timed_span_result(lease, gen.key, 2000);
    REQUIRE(span.has_value());
    CHECK(span->submitted_frames == 1);
    CHECK(span->fence.has_value());
}

TEST_CASE("handoff waits for the incoming owner's in-flight ordinary PCM")
{
    Fixture test;
    test.sink->quality = PresentationQuality::Exact;
    const auto owner = test.client();
    const auto voice = test.start(test.client(LaneClass::Speech));
    const auto old = test.start(owner);
    test.sink->limit = 0;
    test.tick();
    test.tick();
    test.sink->limit = 1;
    Lease lease;
    bool requested = false;
    test.sink->during_write = [&]
    {
        if (requested)
            return;
        requested = true;
        const auto result = test.domain.reserve_output(test.admin, owner, ReservationPolicy::AllowSpeech);
        CHECK(result.error == Error::None);
        lease = result.lease;
    };
    test.tick();
    test.sink->during_write = {};
    REQUIRE(test.status(old).submitted_frames > 0);
    const auto tail = test.service.fence(old, owner);
    REQUIRE(tail);
    REQUIRE(test.service.poll(*tail, owner, FenceRequirement::Exact) == FenceResult::Pending);
    CHECK(test.service.pause(voice, voice.client) == Error::None);
    test.tick();
    CHECK(test.domain.transport_status(lease).reservation == ReservationState::Pending);
    test.sink->observation = {PresentationQuality::Exact, tail->frame_end, tail->frame_end};
    test.tick();
    CHECK(test.domain.transport_status(lease).reservation == ReservationState::Held);
}

TEST_CASE("unrelated speech tail cannot prevent idle-holder release")
{
    Fixture test;
    const auto lease = hold_route(test, test.client(), ReservationPolicy::AllowSpeech);
    const auto voice = test.start(test.client(LaneClass::Speech));
    test.tick();
    test.tick();
    REQUIRE(test.status(voice).submitted_frames > 0);
    REQUIRE(test.service.pause(voice, voice.client) == Error::None);
    REQUIRE(test.domain.release_output(lease) == Error::None);
    test.elapse_block();
    test.tick();
    CHECK(test.domain.transport_status(lease).reservation == ReservationState::Invalid);
    CHECK_FALSE(test.status(voice).terminal);
}

TEST_CASE("route fault retires a timed worker holding EOF with a presented prefix")
{
    const std::array<int16_t, 1> pcm{101};
    const PcmMemory source{{8000, 1}, pcm};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(), adapters);
    const auto owner = test.client();
    const auto lease = hold_route(test, owner);
    const auto gen = test.domain.prepare_timed(lease, {});
    REQUIRE(gen.error == Error::None);
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, gen.key, {0, 1, 0, 1000, epoch}) == Error::None);
    physical_slot(test, 1000, 8);
    const auto fence = test.service.fence(gen.key, owner);
    REQUIRE(fence);
    test.sink->observation = {PresentationQuality::Exact, 1, 1};
    test.tick();
    REQUIRE(test.service.poll(*fence, owner, FenceRequirement::Exact) == FenceResult::Presented);
    REQUIRE_FALSE(test.status(gen.key).terminal);
    test.sink->fault_error = Error::Output;
    for (int i = 0; i < 5; ++i)
        test.tick();
    CHECK(test.service.poll(*fence, owner, FenceRequirement::Exact) == FenceResult::Presented);
    CHECK(test.status(gen.key).terminal == Terminal::Failed);
    CHECK(test.status(gen.key).cleanup == Cleanup::Released);
}

TEST_CASE("a rejected estimated offer must not irreversibly skip an unelapsed slot")
{
    const std::array<int16_t, 4> pcm{101, 202, 303, 404};
    const PcmMemory source{{8000, 1}, pcm};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(), adapters);
    const auto lease = hold_route(test, test.client());
    const auto gen = test.domain.prepare_timed(lease, {});
    REQUIRE(gen.error == Error::None);
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, gen.key, {0, 4, 0, 1000, epoch}) == Error::None);
    test.clock->time = 900;
    test.sink->physical = {PresentationQuality::Estimated, 7, 900, 8, {1000, 1250}, 1};
    test.sink->stale_offer = true;
    test.domain.pump();
    REQUIRE(test.sink->samples.empty());
    test.sink->physical = {PresentationQuality::Estimated, 7, 900, 8, {1000, 1000}, 1};
    test.sink->stale_offer = false;
    test.domain.pump();
    CHECK(test.sink->samples == std::vector<int16_t>{101});
    CHECK(test.status(gen.key).skipped_frames == 0);
}
TEST_CASE("arbitrary adjacent spans preserve rational boundaries including empty output intervals")
{
    constexpr Tick origin = 1000000000000;
    constexpr Tick anchor = 2000000000000;
    const uint64_t native_start = (uint64_t{1} << 53) + 17;
    for (const auto &[in, out] : std::array<std::array<uint32_t, 2>, 6>{{
             {8000, 16000}, {32000, 44100}, {44100, 48000},
             {48000, 44100}, {48000, 16000}, {44100, 44100}}})
    {
        CAPTURE(in);
        CAPTURE(out);
        audio::detail::TimedSchedule split, merged;
        split.native_start = merged.native_start = native_start;
        split.route_epoch = merged.route_epoch = 7;
        constexpr uint64_t count = 503;
        REQUIRE(merged.append({native_start, native_start + count, origin, anchor, 7},
                              in, out) == Error::None);
        uint64_t converted = 0;
        for (uint64_t begin = 0; begin < count;)
        {
            const uint64_t end = std::min(count, begin + (begin < 24 ? 1 : 1 + begin % 13));
            const auto time = begin * ticks_per_second / in;
            REQUIRE(split.append({native_start + begin, native_start + end, origin + time,
                                  anchor + time, 7}, in, out) == Error::None);
            const auto &part = split.intervals[split.head];
            CHECK(part.begin == converted);
            CHECK(part.clock_frame == converted);
            if (in == 48000 && out == 16000 && begin == 1)
                CHECK(part.begin == part.end);
            converted = part.end;
            split.finish_front();
            begin = end;
        }
        CHECK(converted == merged.intervals[merged.head].end);
        CHECK(split.transport_end == merged.transport_end);
        CHECK(split.append({native_start + count, UINT64_MAX, split.transport_end,
                            anchor + split.transport_end - origin, 7}, in, out) == Error::Invalid);
    }
    audio::detail::TimedSchedule schedule;
    schedule.route_epoch = 2;
    CHECK(schedule.append({0, 4, UINT64_MAX - 10, UINT64_MAX - 10, 2},
                          48000, 16000) == Error::Invalid);
    REQUIRE(schedule.append({0, 2, 200, 1000, 2}, 8000, 8000) == Error::None);
    REQUIRE(schedule.append({2, 4, 700, 1500, 2}, 8000, 8000) == Error::None);
    CHECK(schedule.intervals[1].clock_frame == 4);
    CHECK(schedule.append({4, 5, 950, 1800, 2}, 8000, 8000) == Error::Invalid);
}

TEST_CASE("fractionally spaced slot timestamps preserve split resampled PCM")
{
    constexpr std::array<int16_t, 9> pcm{100, 250, 50, -100, 350, -200, 400, 700, -500};
    const PcmMemory narration{{48000, 1}, pcm};
    const std::array adapters{memory_pcm_producer(narration)};
    const auto render = [&](size_t split_at)
    {
        Fixture test(transport_config(44100), adapters);
        const auto lease = hold_route(test, test.client());
        const auto gen = test.domain.prepare_timed(lease, {});
        REQUIRE(gen.error == Error::None);
        test.tick();
        test.tick();
        const auto epoch = test.domain.transport_status(lease).route_epoch;
        REQUIRE(test.domain.publish(lease, gen.key, {0, split_at, 0, 1000, epoch}) == Error::None);
        if (split_at != pcm.size())
        {
            const auto time = split_at * ticks_per_second / 48000;
            REQUIRE(test.domain.publish(lease, gen.key, {split_at, pcm.size(), time,
                                                        1000 + time, epoch}) == Error::None);
        }
        REQUIRE(test.domain.finish_timed(lease, gen.key) == Error::None);
        test.sink->limit = 1;
        for (uint64_t slot = 0; slot < 9; ++slot)
        {
            test.runtime->step_all();
            const auto at = 1000 + slot * ticks_per_second / 44100;
            test.clock->time = at;
            // The next timestamp is explicitly rounded to an integer microsecond.
            test.sink->physical = {PresentationQuality::Exact, slot, at, slot, {at, at}, 1};
            test.domain.pump();
        }
        CHECK(test.status(gen.key).skipped_frames == 0);
        CHECK(test.sink->samples.size() == 9);
        return test.sink->samples;
    };
    const auto merged = render(pcm.size());
    for (size_t split = 1; split < pcm.size(); ++split)
        CHECK(render(split) == merged);
}

TEST_CASE("tentative late prefixes settle only with guarded acceptance")
{
    const std::array<int16_t, 6> pcm{101, 202, 303, 404, 505, 606};
    const PcmMemory source{{8000, 1}, pcm};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(), adapters);
    const auto lease = hold_route(test, test.client());
    const auto gen = test.domain.prepare_timed(lease, {});
    REQUIRE(gen.error == Error::None);
    test.tick();
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, gen.key, {0, 6, 0, 1000, epoch}) == Error::None);
    const auto pending = test.status(gen.key).queued_frames;
    test.clock->time = 900;
    test.sink->stale_offer = true;
    for (const auto upper : {1400, 1375, 1350})
    {
        test.sink->physical = {PresentationQuality::Estimated, 7, 900, 8,
                              {1125, static_cast<Tick>(upper)}, 1};
        test.domain.pump();
        CHECK(test.status(gen.key).skipped_frames == 0);
        CHECK(test.status(gen.key).queued_frames == pending);
        CHECK(test.sink->samples.empty());
    }
    test.sink->stale_offer = false;
    test.domain.pump();
    CHECK(test.sink->samples == std::vector<int16_t>{202});
    CHECK(test.status(gen.key).skipped_frames == 1);
    CHECK(test.status(gen.key).submitted_frames == 1);
}

TEST_CASE("pause receipts distinguish a zero or partial guarded prefix from cancellation")
{
    auto settings = transport_config();
    settings.block_frames = 4;
    const std::array<int16_t, 8> pcm{1, 2, 3, 4, 5, 6, 7, 8};
    const PcmMemory source{{8000, 1}, pcm};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(settings, adapters);
    const auto owner = test.client();
    const auto lease = hold_route(test, owner);
    const auto gen = test.domain.prepare_timed(lease, {});
    REQUIRE(gen.error == Error::None);
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, gen.key, {0, 4, 0, 1000, epoch}) == Error::None);
    size_t accepted = 0;
    SUBCASE("zero acceptance")
    {
        test.sink->limit = 0;
    }
    SUBCASE("partial acceptance")
    {
        test.sink->limit = accepted = 2;
    }
    SUBCASE("partial acceptance with output error")
    {
        test.sink->limit = accepted = 2;
        test.sink->fail_write = true;
    }
    test.sink->during_write = [&]
    {
        CHECK(test.domain.pause_transport(lease, gen.key, TransportStop::Drain) == Error::None);
    };
    test.clock->time = 1000;
    test.sink->physical = {PresentationQuality::Exact, 8, 1000, 8, {1000, 1000}, 4};
    test.domain.pump();
    test.sink->during_write = {};
    const auto receipt = test.domain.timed_span_result(lease, gen.key, 0);
    REQUIRE(receipt.has_value());
    CHECK(receipt->submitted_frames == accepted);
    CHECK(receipt->cancelled_frames == 4 - accepted);
    CHECK(receipt->skipped_frames == 0);
    CHECK(receipt->fence.has_value() == (accepted != 0));
    if (receipt->fence)
        CHECK(receipt->fence->frame_end == accepted);
    if (!test.sink->fail_write)
    {
        test.sink->observation = {PresentationQuality::Exact, accepted, accepted};
        test.tick();
        const auto successor = test.domain.prepare_timed(lease, {}, 1);
        REQUIRE(successor.error == Error::None);
        CHECK(test.domain.timed_span_result(lease, gen.key, 0).has_value());
        CHECK_FALSE(test.domain.timed_span_result(lease, successor.key, 0).has_value());
    }
}

TEST_CASE("exclusive timed PCM refills guarded space without waiting for ordinary render credit")
{
    auto settings = transport_config();
    settings.block_frames = 4;
    settings.prebuffer = 1000;
    const std::array<int16_t, 8> pcm{-32768, -19, 93, 0, 827, -731, 19, 32767};
    const PcmMemory source{{8000, 1}, pcm};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(settings, adapters);
    const auto owner = test.client();
    const auto lease = hold_route(test, owner);
    const auto prepared = test.domain.prepare_timed(lease, {});
    REQUIRE(prepared.error == Error::None);
    test.tick();
    test.tick();
    test.tick();
    REQUIRE(test.status(prepared.key).queued_frames == pcm.size());
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, prepared.key, {0, pcm.size(), 0, 1000, epoch}) == Error::None);
    REQUIRE(test.domain.finish_timed(lease, prepared.key) == Error::None);
    test.clock->time = 1000;
    test.sink->physical = {PresentationQuality::Exact, 8, 1000, 8, {1000, 1000}, 4};
    test.sink->limit = 3;
    test.domain.pump();
    REQUIRE(test.status(prepared.key).submitted_frames == 3);
    test.sink->stale_offer = true;
    test.domain.pump();
    CHECK(test.status(prepared.key).submitted_frames == 3);
    CHECK(test.status(prepared.key).queued_frames == 5);
    test.sink->stale_offer = false;
    test.sink->limit = 4;
    test.domain.pump();
    test.domain.pump();
    CHECK(test.clock->now() == 1000);
    CHECK(test.sink->samples == std::vector<int16_t>(pcm.begin(), pcm.end()));
    const auto receipt = test.domain.timed_span_result(lease, prepared.key, 0);
    REQUIRE(receipt);
    CHECK(receipt->first_slot == 8);
    CHECK(receipt->last_slot == 15);
    CHECK(receipt->submitted_frames == pcm.size());
    CHECK(receipt->skipped_frames == 0);
}

TEST_CASE("an unproven affected handoff times out without giving up a quarantined sink")
{
    auto settings = config(1);
    settings.sink_timeout = 2000;
    Fixture test(settings, producers);
    const auto old = test.start(test.client());
    const auto speech = test.start(test.client(LaneClass::Speech));
    test.tick();
    test.tick();
    REQUIRE(test.status(old).submitted_frames != 0);
    CHECK(test.service.pause(speech, speech.client) == Error::None);
    const auto owner = test.client();
    const auto lease = test.domain.reserve_output(test.admin, owner, ReservationPolicy::AllowSpeech);
    REQUIRE(lease.error == Error::None);
    test.tick();
    CHECK(test.domain.transport_status(lease.lease).reservation == ReservationState::Pending);
    test.sink->close_result = SinkClose::Pending;
    test.clock->time += settings.sink_timeout;
    test.tick();
    const auto blocked = test.domain.transport_status(lease.lease);
    CHECK(blocked.handoff_error == Error::Timeout);
    CHECK(blocked.reservation == ReservationState::Pending);
    CHECK(test.domain.prepare_timed(lease.lease, {}).error == Error::Busy);
    test.sink->close_result = SinkClose::Quiet;
    test.tick();
    CHECK(test.domain.transport_status(lease.lease).reservation == ReservationState::Held);
    CHECK(test.domain.route_status().presentation.presented_end == 0);
}

TEST_CASE("malformed timed forecasts fail before accepting output")
{
    const std::array<int16_t, 4> pcm{1, 2, 3, 4};
    const PcmMemory source{{8000, 1}, pcm};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(), adapters);
    const auto lease = hold_route(test, test.client());
    const auto gen = test.domain.prepare_timed(lease, {});
    REQUIRE(gen.error == Error::None);
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, gen.key, {0, 4, 0, 1000, epoch}) == Error::None);
    OutputClock bad{PresentationQuality::Estimated, 8, 1000, 8, {1001, 1000}, 1};
    SUBCASE("future observation") { bad.observed_at = 1001; bad.next_time = {1000, 1000}; }
    SUBCASE("elapsed beyond offered slot") { bad.elapsed_frames = 9; bad.next_time = {1000, 1000}; }
    SUBCASE("range overflows slot space")
    {
        bad.next_frame = UINT64_MAX;
        bad.contiguous = 2;
        bad.next_time = {1000, 1000};
    }
    test.clock->time = 1000;
    test.sink->physical = bad;
    test.domain.pump();
    CHECK(test.domain.route_status().error == Error::Output);
    CHECK(test.sink->samples.empty());
    const auto cancelled = test.domain.timed_span_result(lease, gen.key, 0);
    REQUIRE(cancelled);
    CHECK(cancelled->cancelled_frames == 4);
    CHECK(cancelled->submitted_frames == 0);
}
TEST_CASE("route failure settles pending timed work and preserves independently completed spans")
{
    const std::array<int16_t, 8> pcm{101, 202, 303, 404, 505, 606, 707, 808};
    const PcmMemory source{{8000, 1}, pcm};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(), adapters);
    const auto owner = test.client();
    const auto lease = hold_route(test, owner);
    const auto gen = test.domain.prepare_timed(lease, {});
    REQUIRE(gen.error == Error::None);
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, gen.key, {0, 1, 0, 1000, epoch}) == Error::None);
    REQUIRE(test.domain.publish(lease, gen.key, {1, 4, 125, 1125, epoch}) == Error::None);
    test.clock->time = 1000;
    test.sink->physical = {PresentationQuality::Exact, 8, 1000, 8, {1000, 1000}, 1};
    test.domain.pump();
    const auto first = test.domain.timed_span_result(lease, gen.key, 0);
    REQUIRE(first);
    REQUIRE(first->fence);
    test.sink->observation = {PresentationQuality::Exact, 1, 1};
    REQUIRE(test.domain.finish_timed(lease, gen.key) == Error::None);
    test.sink->fault_error = Error::Source;
    test.tick();
    test.tick();
    CHECK(test.service.poll(*first->fence, owner, FenceRequirement::Exact) == FenceResult::Presented);
    const auto last = test.domain.timed_span_result(lease, gen.key, 125);
    REQUIRE(last);
    CHECK(last->cancelled_frames == 3);
    CHECK_FALSE(last->fence);
    CHECK(test.status(gen.key).terminal == Terminal::Failed);
    CHECK(test.status(gen.key).error == Error::Source);
    CHECK(test.status(gen.key).cleanup == Cleanup::Released);
    CHECK(test.domain.transport_status(lease).reservation == ReservationState::Held);
    CHECK(test.domain.release_output(lease) == Error::None);
    test.tick();
    CHECK(test.domain.transport_status(lease).reservation == ReservationState::Invalid);
}

TEST_CASE("compatible speech does not hold back a paused transport with no committed audio")
{
    const std::array<int16_t, 12> pcm{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    const PcmMemory source{{8000, 1}, pcm};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(), adapters);
    const auto owner = test.client();
    const auto lease = hold_route(test, owner, ReservationPolicy::AllowSpeech);
    const auto voice = test.start(test.client(LaneClass::Speech));
    const auto gen = test.domain.prepare_timed(lease, {});
    REQUIRE(gen.error == Error::None);
    test.tick();
    test.tick();
    REQUIRE(test.status(voice).submitted_frames);
    REQUIRE(test.status(gen.key).submitted_frames == 0);
    CHECK(test.service.pause(voice, voice.client) == Error::None);
    CHECK(test.domain.pause_transport(lease, gen.key, TransportStop::Drain, 25) == Error::None);
    test.tick();
    CHECK(test.domain.transport_status(lease).transport_time == 25);
    const auto next = test.domain.prepare_timed(lease, {}, 1);
    REQUIRE(next.error == Error::None);
    CHECK(next.key.generation != gen.key.generation);
    CHECK_FALSE(test.status(voice).terminal);
}

TEST_CASE("an explicit exclusive discard resolves the affected committed tail")
{
    const std::array<int16_t, 4> pcm{10, 20, 30, 40};
    const PcmMemory source{{8000, 1}, pcm};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(), adapters);
    test.sink->immediate_discard = true;
    const auto owner = test.client();
    const auto lease = hold_route(test, owner);
    const auto gen = test.domain.prepare_timed(lease, {});
    REQUIRE(gen.error == Error::None);
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, gen.key, {0, 4, 0, 1000, epoch}) == Error::None);
    test.sink->during_write = [&]
    {
        CHECK(test.domain.release_output(lease, TransportStop::Discard) == Error::None);
    };
    test.clock->time = 1000;
    test.sink->physical = {PresentationQuality::Exact, 8, 1000, 8, {1000, 1000}, 1};
    test.domain.pump();
    test.sink->during_write = {};
    test.tick();
    const auto receipt = test.domain.timed_span_result(lease, gen.key, 0);
    REQUIRE(receipt);
    REQUIRE(receipt->fence);
    CHECK(receipt->submitted_frames == 1);
    CHECK(receipt->cancelled_frames == 3);
    CHECK(test.service.poll(*receipt->fence, owner, FenceRequirement::Exact) == FenceResult::Invalidated);
    CHECK(test.domain.transport_status(lease).reservation == ReservationState::Invalid);
    CHECK(test.domain.route_status().error == Error::None);
}
TEST_CASE("route fault preserves a sealed timed generation proven by the fault observation")
{
    const std::array<int16_t, 4> pcm{101, 202, 303, 404};
    const PcmMemory source{{8000, 1}, pcm};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(), adapters);
    const auto owner = test.client();
    const auto lease = hold_route(test, owner);
    const auto gen = test.domain.prepare_timed(lease, {});
    REQUIRE(gen.error == Error::None);
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, gen.key, {0, 1, 0, 1000, epoch}) == Error::None);
    physical_slot(test, 1000, 8);
    REQUIRE(test.domain.finish_timed(lease, gen.key) == Error::None);
    test.sink->observation = {PresentationQuality::Exact, 1, 1};
    test.sink->fault_error = Error::Output;
    test.tick();
    test.tick();
    CHECK(test.status(gen.key).terminal == Terminal::Completed);
    CHECK(test.status(gen.key).cleanup == Cleanup::Released);
    const auto receipt = test.domain.timed_span_result(lease, gen.key, 0);
    REQUIRE(receipt);
    REQUIRE(receipt->fence);
    CHECK(test.service.poll(*receipt->fence, owner, FenceRequirement::Exact) == FenceResult::Presented);
    CHECK(test.domain.route_status().error == Error::Output);
}
TEST_CASE("a rejected mixed offer leaves the timed slot available for a fresh selection")
{
    const std::array<int16_t, 5> narration{200, 250, 300, 350, 400};
    const std::array<int16_t, 5> speech{100, 100, 100, 100, 100};
    const PcmMemory first{{8000, 1}, narration};
    const PcmMemory second{{8000, 1}, speech};
    const std::array adapters{memory_pcm_producer(first), memory_pcm_producer(second)};
    Fixture test(transport_config(), adapters);
    const auto lease = hold_route(test, test.client(), ReservationPolicy::AllowSpeech);
    const auto gen = test.domain.prepare_timed(lease, {});
    REQUIRE(gen.error == Error::None);
    test.sink->limit = 0;
    const auto voice = test.start(test.client(LaneClass::Speech), {"voice", 1});
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, gen.key, {0, 4, 0, 1000, epoch}) == Error::None);
    test.sink->stale_offer = true;
    test.sink->limit = 1;
    test.clock->time = 1000;
    test.sink->physical = {PresentationQuality::Estimated, 7, 1000, 8, {1000, 1100}, 1};
    test.domain.pump();
    REQUIRE(test.sink->timed_writes);
    CHECK(test.sink->samples.empty());
    CHECK(test.status(voice).submitted_frames == 0);
    CHECK(test.status(gen.key).submitted_frames == 0);
    CHECK(test.status(gen.key).skipped_frames == 0);

    test.sink->stale_offer = false;
    test.domain.pump();
    CHECK(test.sink->samples == std::vector<int16_t>{300});
    CHECK(test.status(voice).submitted_frames == 1);
    CHECK(test.status(gen.key).submitted_frames == 1);
    CHECK(test.status(gen.key).skipped_frames == 0);
}
TEST_CASE("the shared timed scheduler feeds exact relative slots into the Classic ring")
{
    class Driver final : public ClassicDacDriver
    {
    public:
        Error start(ClassicDacSink &, uint32_t requested, uint32_t &effective) noexcept override
        {
            effective = requested;
            return Error::None;
        }
        Error stop() noexcept override { return Error::None; }
    };
    std::array<int16_t, 2600> samples{};
    samples.fill(1500);
    samples[0] = 24000;
    const PcmMemory audio{{16000, 1}, samples};
    const std::array adapters{memory_pcm_producer(audio)};
    auto settings = transport_config(32000);
    settings.block_frames = 64;
    settings.prebuffer = 100000;
    settings.media.resources.psram = 24000;
    Fixture test(settings, adapters);
    auto device = std::make_unique<ClassicDacSink>(std::make_unique<Driver>());
    auto &dac = *device;
    test.sink->device = std::move(device);
    const auto owner = test.client();
    const auto lease = hold_route(test, owner);
    const auto started = test.domain.prepare_timed(lease, {});
    REQUIRE(started.error == Error::None);
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    constexpr Tick anchor = 101003;
    REQUIRE(test.domain.publish(lease, started.key, {0, 1600, 0, anchor, epoch}) == Error::None);
    REQUIRE(test.domain.publish(lease, started.key, {1600, 2240, 102500, anchor + 102500, epoch}) ==
            Error::None);
    REQUIRE(test.domain.finish_timed(lease, started.key) == Error::None);
    std::array<std::array<uint16_t, 128>, 4> dma{};
    for (unsigned t = 500; t <= 310000; t += 500)
    {
        test.clock->time = t;
        if (t % 4000 == 0 && dac.stats().open)
        {
            auto &buf = dma[(t / 4000 - 1) % dma.size()];
            CHECK(dac.refill(buf.data(), buf.size(), t) == DacFault::None);
        }
        test.tick();
    }
    const auto first = test.domain.timed_span_result(lease, started.key, 0);
    const auto second = test.domain.timed_span_result(lease, started.key, 102500);
    REQUIRE(first);
    REQUIRE(second);
    REQUIRE(first->first_slot);
    REQUIRE(second->first_slot);
    CHECK(first->submitted_frames == 3200);
    CHECK(second->submitted_frames == 1280);
    CHECK(*second->first_slot == *first->first_slot + 3280);
    CHECK(dac.stats().first_timed_window.earliest >= anchor);
    CHECK(dac.stats().digital_first_slot == *first->first_slot);
    CHECK(test.status(started.key).presentation.presented_frames == 4480);
    CHECK(test.status(started.key).terminal == Terminal::Completed);
}
TEST_CASE("the Classic timed ring sustains the connected 44.1 kHz diagnostic cadence")
{
    class Driver final : public ClassicDacDriver
    {
    public:
        Error start(ClassicDacSink &, uint32_t requested, uint32_t &effective) noexcept override
        {
            effective = requested;
            return Error::None;
        }
        Error stop() noexcept override { return Error::None; }
    };
    std::vector<int16_t> samples(68000, 1500);
    samples[0] = 24000;
    ChunkedInput storage{{44100, 1}, samples, 2048, 24576};
    const std::array adapters{chunked_pcm(storage)};
    auto settings = transport_config(44100);
    settings.block_frames = 480;
    settings.prebuffer = 500000;
    settings.media.resources.psram = 50000;
    Fixture test(settings, adapters);
    auto device = std::make_unique<ClassicDacSink>(std::make_unique<Driver>());
    auto &dac = *device;
    test.sink->device = std::move(device);
    const auto owner = test.client();
    const auto lease = hold_route(test, owner);
    const auto started = test.domain.prepare_timed(lease, {});
    REQUIRE(started.error == Error::None);
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    for (size_t step = 0; step < 64; ++step)
        test.runtime->step_all();
    test.domain.pump();
    REQUIRE(test.status(started.key).queued_frames >= 22050);
    constexpr Tick anchor = 105013;
    constexpr uint64_t length = 66150;
    REQUIRE(test.domain.publish(lease, started.key, {0, length, 0, anchor, epoch}) == Error::None);
    REQUIRE(test.domain.finish_timed(lease, started.key) == Error::None);
    std::array<std::array<uint16_t, 128>, 4> dma{};
    Tick pump = 2000;
    Tick source_ready = 10000;
    constexpr std::array<Tick, 5> service_delays{10000, 64000, 28000, 18000, 42000};
    size_t reads = 0;
    uint64_t eof = 1;
    while (pump < 1760000)
    {
        const auto callback = eof * 128 * ticks_per_second / 44100;
        if (source_ready <= std::min(callback, pump))
        {
            test.clock->time = source_ready;
            storage.available = std::min(samples.size(), storage.available + 2048);
            source_ready += service_delays[reads++ % service_delays.size()];
        }
        else if (callback <= pump)
        {
            test.clock->time = callback;
            if (dac.stats().open)
            {
                auto &buf = dma[(eof - 1) % dma.size()];
                REQUIRE(dac.refill(buf.data(), buf.size(), callback) == DacFault::None);
            }
            ++eof;
        }
        else
        {
            test.clock->time = pump;
            for (size_t step = 0; step < 12; ++step)
                test.runtime->step_all();
            for (size_t step = 0; step < 8; ++step)
                test.domain.pump();
            pump += 2000;
        }
    }
    const auto receipt = test.domain.timed_span_result(lease, started.key, 0);
    REQUIRE(receipt);
    CHECK(receipt->submitted_frames == length);
    CHECK(receipt->skipped_frames == 0);
    CHECK(test.status(started.key).presentation.presented_frames == length);
    CHECK(test.status(started.key).terminal == Terminal::Completed);
}
TEST_CASE("Classic timed PCM skips only unavailable slots and recovers when delivery catches up")
{
    class Driver final : public ClassicDacDriver
    {
    public:
        Error start(ClassicDacSink &, uint32_t requested, uint32_t &effective) noexcept override
        {
            effective = requested;
            return Error::None;
        }
        Error stop() noexcept override { return Error::None; }
    };
    constexpr uint32_t rate = 44100;
    constexpr size_t length = 3 * rate;
    constexpr size_t prefill = rate / 2;
    constexpr Tick anchor = 105013;
    constexpr Tick source_resume = 700000;
    Tick chunk_interval = 0;
    SUBCASE("continuing deficit prevents recovery") { chunk_interval = 64000; }
    SUBCASE("faster sequential delivery catches up") { chunk_interval = 16000; }

    std::vector<int16_t> samples(length);
    for (size_t frame = 0; frame < length; ++frame)
        samples[frame] = static_cast<int16_t>((1 + (frame * 31) % 127) * 256);
    ChunkedInput source{{rate, 1}, samples, 2048, prefill};
    const std::array adapters{chunked_pcm(source)};
    auto settings = transport_config(rate);
    settings.block_frames = 480;
    settings.prebuffer = 500000;
    settings.media.resources.psram = 50000;
    Fixture test(settings, adapters);
    auto device = std::make_unique<ClassicDacSink>(std::make_unique<Driver>());
    auto &dac = *device;
    test.sink->device = std::move(device);
    const auto owner = test.client();
    const auto lease = hold_route(test, owner);
    const auto prepared = test.domain.prepare_timed(lease, {});
    REQUIRE(prepared.error == Error::None);
    test.tick();
    test.tick();
    for (size_t step = 0; step < 64; ++step)
        test.runtime->step_all();
    test.domain.pump();
    REQUIRE(test.status(prepared.key).queued_frames == prefill);
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, prepared.key, {0, length, 0, anchor, epoch}) == Error::None);
    REQUIRE(test.domain.finish_timed(lease, prepared.key) == Error::None);

    std::array<std::array<uint16_t, 128>, 4> dma{};
    std::vector<uint16_t> digital;
    digital.reserve(length + rate);
    std::vector<size_t> available_at_refill;
    available_at_refill.reserve(length / 128 + rate / 128);
    Tick pump = 2000;
    Tick worker = 3100;
    Tick source_ready = source_resume;
    uint64_t eof = 1;
    while (pump < 3400000)
    {
        const Tick callback = eof * 128 * ticks_per_second / rate;
        const Tick next = std::min({callback, pump, worker, source_ready});
        test.clock->time = next;
        if (next == callback)
        {
            if (!dac.stats().open)
                break;
            auto &buffer = dma[(eof - 1) % dma.size()];
            digital.insert(digital.end(), buffer.begin(), buffer.end());
            available_at_refill.push_back(source.available);
            REQUIRE(dac.refill(buffer.data(), buffer.size(), callback) == DacFault::None);
            ++eof;
        }
        else if (next == source_ready)
        {
            source.available = std::min(samples.size(), source.available + source.chunk);
            source_ready += chunk_interval;
        }
        else if (next == worker)
        {
            for (unsigned step = 0; step < 4; ++step)
                test.runtime->step_all();
            worker += 1000;
        }
        else
        {
            test.domain.pump();
            test.domain.pump();
            for (unsigned pass = 0; pass < 6; ++pass)
            {
                const auto accepted = test.domain.route_status().accepted_frames;
                test.domain.pump();
                if (accepted == test.domain.route_status().accepted_frames)
                    break;
            }
            pump += 2000;
        }
    }
    const auto receipt = test.domain.timed_span_result(lease, prepared.key, 0);
    REQUIRE(receipt);
    REQUIRE(receipt->first_slot);
    REQUIRE(receipt->last_slot);
    REQUIRE(receipt->fence);
    const auto origin = *receipt->first_slot;
    const auto nominal_start = (anchor * rate + ticks_per_second - 1) / ticks_per_second;
    CHECK(origin >= nominal_start);
    CHECK(origin <= nominal_start + 129);
    REQUIRE(origin < digital.size());
    size_t submitted = 0;
    size_t wrong_slot = length;
    size_t avoidable_skip = length;
    const size_t observed = std::min<uint64_t>(length, digital.size() - origin);
    REQUIRE(origin / 128 >= dma.size());
    REQUIRE((origin + observed - 1) / 128 - dma.size() < available_at_refill.size());
    for (size_t frame = 0; frame < observed; ++frame)
    {
        const auto slot = origin + frame;
        const auto sample = digital[slot];
        // A refill can commit only the samples released before the callback.
        const auto refill = slot / 128 - dma.size();
        const auto available = available_at_refill[refill];
        if (sample == 0x8000)
        {
            // Allow one worker activation plus the 2 ms coordinator wake phase.
            const auto earlier = refill ? available_at_refill[refill - 1] : available;
            if (frame < earlier)
                avoidable_skip = std::min(avoidable_skip, frame);
        }
        else
        {
            ++submitted;
            if (frame >= available || sample != 0x8000 + samples[frame])
                wrong_slot = std::min(wrong_slot, frame);
        }
    }
    CHECK(wrong_slot == length);
    CHECK(avoidable_skip == length);
    CHECK(receipt->submitted_frames == submitted);
    CHECK(receipt->skipped_frames == length - submitted);
    CHECK(receipt->cancelled_frames == 0);
    CHECK(test.service.poll(*receipt->fence, owner, FenceRequirement::AllowEstimate) ==
          FenceResult::Presented);
    CHECK(test.status(prepared.key).presentation.presented_frames == submitted);
    if (chunk_interval == 64000)
    {
        CHECK(submitted == prefill);
        CHECK(*receipt->last_slot == origin + prefill - 1);
        CHECK(observed >= source.available);
    }
    else
    {
        CHECK(submitted > length * 9 / 10);
        CHECK(submitted < length);
        CHECK(observed == length);
        CHECK(*receipt->last_slot == origin + length - 1);
    }
    REQUIRE(test.domain.release_output(lease) == Error::None);
    test.tick();
    CHECK(test.domain.transport_status(lease).reservation == ReservationState::Invalid);
}

TEST_CASE("Classic DMA presents ordered PCM over randomized drain and resume cycles")
{
    class Driver final : public ClassicDacDriver
    {
    public:
        Error start(ClassicDacSink &, uint32_t rate, uint32_t &effective) noexcept override
        {
            effective = rate;
            return Error::None;
        }
        Error stop() noexcept override { return Error::None; }
        void before_timed_commit() noexcept override
        {
            if (interrupt_commit)
                interrupt_commit();
        }
        std::function<void()> interrupt_commit;
    };
    const auto *const selected_seed = std::getenv("FN_AUDIO_TIMING_SEED");
    unsigned guarded_callbacks = 0;
    unsigned prefix_callbacks = 0;
    unsigned commit_callbacks = 0;
    size_t ran = 0;
    for (uint32_t seed = 1; seed <= 96; ++seed)
    {
        if (selected_seed && std::to_string(seed) != selected_seed)
            continue;
        ++ran;
        uint32_t random_state = seed;
        const auto random = [&]() {
            random_state ^= random_state << 13;
            random_state ^= random_state >> 17;
            random_state ^= random_state << 5;
            return random_state;
        };
        const bool exclusive = seed > 64;
        constexpr std::array<uint32_t, 4> rates{44100, 32000, 22050, 19608};
        const uint32_t rate = exclusive ? rates[seed % rates.size()] : seed % 2 ? 44100 : 32000;
        const auto frame_us = [rate](uint64_t frames) { return frames * 1000000 / rate; };
        std::array<int16_t, 6000> media{};
        for (auto &sample : media)
            sample = static_cast<int16_t>((static_cast<int>(random() % 32) - 96) * 256);
        std::array<int16_t, 1600> speech{};
        speech.fill(64 * 256);
        const PcmMemory source{{rate, 1}, media};
        const PcmMemory voice{{rate, 1}, speech};
        const std::array adapters{memory_pcm_producer(source), memory_pcm_producer(voice)};
        auto settings = transport_config(rate);
        settings.block_frames = 480;
        settings.prebuffer = rate < 32000 ? 250000 : 150000;
        settings.speech_prebuffer = 40000;
        settings.media.resources.psram = 32000;
        settings.speech.resources.psram = 6000;
        Fixture test(settings, adapters);
        auto driver = std::make_unique<Driver>();
        auto &events = *driver;
        auto device = std::make_unique<ClassicDacSink>(std::move(driver), exclusive
            ? ClassicDacSink::TimedSpeech::Disabled : ClassicDacSink::TimedSpeech::Enabled);
        auto &dac = *device;
        test.sink->device = std::move(device);
        const auto owner = test.client();
        const auto speaker = test.client(LaneClass::Speech);
        if (exclusive)
            CHECK(test.domain.reserve_output(test.admin, owner, ReservationPolicy::AllowSpeech).error ==
                  Error::Unsupported);
        std::array<std::array<uint16_t, 128>, 4> dma{};
        std::vector<uint16_t> digital;
        digital.reserve(8192);
        uint64_t eof = 1;
        Tick opened_at = 0;
        test.sink->during_open = [&] {
            for (auto &descriptor : dma)
                descriptor.fill(0x8000);
            digital.clear();
            opened_at = test.clock->now();
            eof = 1;
        };
        const auto eof_at = [&] { return opened_at + frame_us(eof * 128); };
        const auto callback = [&] {
            const auto now = eof_at();
            auto &recent = dma[(eof - 1) % 4];
            digital.insert(digital.end(), recent.begin(), recent.end());
            test.clock->time = now;
            REQUIRE(dac.refill(recent.data(), recent.size(), now) == DacFault::None);
            ++eof;
        };
        std::array<size_t, 2> mixed_cycles{};
        bool interrupt_commit = false;
        test.sink->before_timed_write = [&](const OutputClock &offer) {
            interrupt_commit = false;
            if (eof_at() - test.clock->now() < 260 && random() % 2 == 0)
            {
                ++guarded_callbacks;
                prefix_callbacks += offer.compatible_prefix;
                interrupt_commit = random() % 2 == 0;
                if (!interrupt_commit)
                    callback();
            }
        };
        events.interrupt_commit = [&] {
            if (interrupt_commit)
            {
                interrupt_commit = false;
                ++commit_callbacks;
                callback();
            }
        };
        Tick pump = test.clock->now();
        Tick worker = pump;
        const auto advance = [&](Tick until) {
            while (test.clock->now() < until)
            {
                const auto next_eof = dac.stats().open ? eof_at() : until + 1;
                const auto next = std::min({next_eof, pump, worker});
                if (next > until)
                    break;
                if (next == next_eof)
                    callback();
                else if (next == worker)
                {
                    test.clock->time = std::max(next, test.clock->now());
                    for (unsigned step = 0; step < 6; ++step)
                        test.runtime->step_all();
                    // Include waits that span a 100 Hz scheduler tick.
                    worker = test.clock->now() + (random() % 13 == 0 ? 10000 : 200 + random() % 1800);
                }
                else
                {
                    test.clock->time = std::max(next, test.clock->now());
                    test.sink->limit = random() % 5 == 0 ? 1 + random() % 127 : 480;
                    test.domain.pump();
                    test.domain.pump();
                    for (unsigned pass = 0; pass < 6; ++pass)
                    {
                        const auto accepted = test.domain.route_status().accepted_frames;
                        test.domain.pump();
                        if (test.domain.route_status().accepted_frames == accepted)
                            break;
                    }
                    const auto jitter = random() % 12 == 0 ? 5000 : random() % 380;
                    pump = test.clock->now() + 1800 + jitter;
                }
            }
            test.clock->time = std::max(test.clock->now(), until);
        };
        for (unsigned cycle = 0; cycle < 104; ++cycle)
        {
            CAPTURE(seed);
            CAPTURE(cycle);
            const auto lease = hold_route(test, owner, exclusive
                ? ReservationPolicy::Exclusive : ReservationPolicy::AllowSpeech);
            uint64_t old_epoch = 0;
            Key old_key{};
            for (unsigned stage = 0; stage < 2; ++stage)
            {
                CAPTURE(stage);
                const uint64_t native = stage ? 3072 : 0;
                const auto prepared = test.domain.prepare_timed(lease, {}, native);
                REQUIRE(prepared.error == Error::None);
                advance(test.clock->now() + (exclusive ? 52000 : 34000));
                const auto transport = test.domain.transport_status(lease);
                REQUIRE(transport.route_epoch > old_epoch);
                REQUIRE(test.status(prepared.key).queued_frames >= (stage ? 512 : 4608));
                REQUIRE(transport.clock.quality == PresentationQuality::Estimated);
                const Tick anchor = test.clock->now() + 40000 + random() % 12000;
                const Tick transport_at = stage ? 900000 : 0;
                constexpr uint64_t first_frames = 512;
                const auto interval = frame_us(1024) + 3;
                REQUIRE(test.domain.publish(lease, prepared.key,
                    {native, native + first_frames, transport_at, anchor, transport.route_epoch}) == Error::None);
                if (!stage)
                    REQUIRE(test.domain.publish(lease, prepared.key,
                        {first_frames, 4608, interval, anchor + interval, transport.route_epoch}) == Error::None);
                else
                    CHECK(test.domain.publish(lease, old_key,
                        {native, native + first_frames, 0, anchor, old_epoch}) == Error::Stale);
                REQUIRE(test.domain.finish_timed(lease, prepared.key) == Error::None);
                advance(anchor - 36000 + random() % 9000);
                const auto notification = test.service.play(speaker, {"notification", 1});
                REQUIRE(notification.error == (exclusive ? Error::Busy : Error::None));
                if (exclusive)
                    CHECK(test.domain.usage().speech.sessions == 0);
                if (!stage)
                {
                    const auto pause_after = exclusive ? std::max<Tick>(41000, interval + 14000) : 41000;
                    advance(anchor + pause_after + random() % 5000);
                    REQUIRE(test.domain.pause_transport(lease, prepared.key, TransportStop::Drain, 900000) ==
                            Error::None);
                }
                advance(anchor + (exclusive ? 200000 : 130000));
                CHECK_FALSE(dac.stats().open);
                CHECK(test.domain.route_status().error == Error::None);
                CHECK(test.status(prepared.key).skipped_frames == 0);
                if (!exclusive)
                    CHECK(test.status(notification.key).presentation.presented_frames == speech.size());
                const auto first = test.domain.timed_span_result(lease, prepared.key, transport_at);
                REQUIRE(first);
                REQUIRE(first->first_slot);
                REQUIRE(first->last_slot);
                REQUIRE(first->fence);
                const uint64_t earliest = ((anchor - opened_at) * rate + 999999) / 1000000;
                CHECK(*first->first_slot >= earliest);
                CHECK(*first->first_slot <= earliest + 129);
                CHECK(first->submitted_frames == first_frames);
                CHECK(*first->last_slot == *first->first_slot + first_frames - 1);
                CHECK(test.service.poll(*first->fence, owner, FenceRequirement::AllowEstimate) ==
                      FenceResult::Presented);
                const auto second = stage ? std::optional<TimedSpanResult>{} :
                    test.domain.timed_span_result(lease, prepared.key, interval);
                uint64_t second_slot = 0;
                size_t second_size = 0;
                if (!stage)
                {
                    REQUIRE(second);
                    REQUIRE(second->first_slot);
                    second_slot = *first->first_slot + (interval * rate + 999999) / 1000000;
                    second_size = second->submitted_frames;
                    CHECK(second_size > 0);
                    CHECK(second->skipped_frames == 0);
                    CHECK(second_size + second->cancelled_frames == 4096);
                    CHECK(*second->first_slot == second_slot);
                }
                size_t voice_frames = 0;
                size_t mixed_frames = 0;
                size_t bad_slot = digital.size();
                for (size_t slot = 0; slot < digital.size(); ++slot)
                {
                    int expected = 128;
                    if (slot >= *first->first_slot && slot <= *first->last_slot)
                        expected += media[native + slot - *first->first_slot] / 256;
                    if (slot >= second_slot && slot < second_slot + second_size)
                        expected += media[first_frames + slot - second_slot] / 256;
                    if (digital[slot] == (expected + 64) * 256)
                    {
                        ++voice_frames;
                        mixed_frames += expected != 128;
                    }
                    else if (digital[slot] != expected * 256)
                        bad_slot = std::min(bad_slot, slot);
                }
                CHECK(bad_slot == digital.size());
                CHECK(voice_frames == (exclusive ? 0 : speech.size()));
                mixed_cycles[stage] += mixed_frames > 0;
                CHECK(dac.stats().peak_queued <= 1024);
                CHECK(test.runtime->allocations == 0);
                old_key = prepared.key;
                old_epoch = transport.route_epoch;
                if (!stage && exclusive)
                {
                    test.clock->time += 60 * ticks_per_second;
                    worker = pump = test.clock->now();
                    CHECK(test.domain.transport_status(lease).reservation == ReservationState::Held);
                    CHECK(test.domain.transport_status(lease).route_epoch == 0);
                    CHECK(test.service.play(speaker, {"notification", 1}).error == Error::Busy);
                    CHECK(test.service.play(owner, {}).error == Error::Busy);
                }
                else if (!stage)
                    advance(test.clock->now() + 500000);
            }
            REQUIRE(test.domain.release_output(lease) == Error::None);
            advance(test.clock->now() + 12000);
            CHECK(test.domain.transport_status(lease).reservation == ReservationState::Invalid);
            if (exclusive)
            {
                const auto media_after = test.start(owner);
                const auto speech_after = test.start(speaker, {"notification", 1});
                CHECK(test.service.stop(media_after, owner) == Error::None);
                CHECK(test.service.stop(speech_after, speaker) == Error::None);
            }
        }
        CAPTURE(seed);
        CHECK((mixed_cycles[0] > 0) == !exclusive);
        CHECK((mixed_cycles[1] > 0) == !exclusive);
    }
    CHECK(ran > 0);
    if (!selected_seed)
    {
        CHECK(guarded_callbacks > 0);
        CHECK(prefix_callbacks > 0);
        CHECK(commit_callbacks > 0);
    }
}


TEST_CASE("a future timed boundary keeps the ordinary compatible render quantum")
{
    auto settings = transport_config();
    settings.block_frames = 16;
    std::array<int16_t, 128> sample{};
    sample.fill(100);
    const PcmMemory source{{8000, 1}, sample};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(settings, adapters);
    const auto lease = hold_route(test, test.client(), ReservationPolicy::AllowSpeech);
    const auto started = test.domain.prepare_timed(lease, {});
    REQUIRE(started.error == Error::None);
    const auto notification = test.start(test.client(LaneClass::Speech));
    test.sink->limit = 0;
    test.tick();
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, started.key, {0, 16, 0, 100000, epoch}) == Error::None);
    test.sink->limit = 32;
    test.sink->physical = {PresentationQuality::Estimated, 7, 1000, 8, {1000, 1100}, 64, 64};
    test.clock->time = 1000;
    test.domain.pump();
    CHECK(test.status(notification).submitted_frames == settings.block_frames);
    CHECK(test.status(started.key).submitted_frames == 0);
}

TEST_CASE("publishing into an empty timed schedule waits for a compatible write to settle")
{
    const std::array<int16_t, 16> pcm{300, 310, 320};
    const PcmMemory source{{8000, 1}, pcm};
    const std::array adapters{memory_pcm_producer(source)};
    Fixture test(transport_config(), adapters);
    const auto lease = hold_route(test, test.client(), ReservationPolicy::AllowSpeech);
    const auto started = test.domain.prepare_timed(lease, {});
    REQUIRE(started.error == Error::None);
    const auto speech = test.start(test.client(LaneClass::Speech));
    test.sink->limit = 0;
    test.tick();
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    test.clock->time = 1000;
    test.sink->limit = 1;
    test.sink->physical = {PresentationQuality::Exact, 7, 1000, 8, {1000, 1000}, 1};
    bool attempted = false;
    test.sink->during_write = [&] {
        attempted = true;
        CHECK(test.domain.publish(lease, started.key, {0, 3, 0, 1000, epoch}) == Error::Busy);
    };
    test.domain.pump();
    REQUIRE(attempted);
    CHECK(test.status(speech).submitted_frames == 1);
    CHECK(test.status(started.key).submitted_frames == 0);
    CHECK(test.status(started.key).skipped_frames == 0);
    test.sink->during_write = {};
    REQUIRE(test.domain.publish(lease, started.key, {0, 3, 0, 1125, epoch}) == Error::None);
    test.clock->time = 1125;
    test.sink->physical = {PresentationQuality::Exact, 8, 1125, 9, {1125, 1125}, 1};
    test.domain.pump();
    CHECK(test.status(started.key).submitted_frames == 1);
    CHECK(test.status(started.key).skipped_frames == 0);
}

TEST_CASE("compatible speech uses only guarded slots before the earliest timed boundary")
{
    const std::array<int16_t, 4> narration{200, 210, 220, 230};
    const std::array<int16_t, 4> speech{100, 100, 100, 100};
    const PcmMemory first{{8000, 1}, narration};
    const PcmMemory second{{8000, 1}, speech};
    const std::array adapters{memory_pcm_producer(first), memory_pcm_producer(second)};
    Fixture test(transport_config(), adapters);
    const auto lease = hold_route(test, test.client(), ReservationPolicy::AllowSpeech);
    const auto timed = test.domain.prepare_timed(lease, {});
    REQUIRE(timed.error == Error::None);
    test.sink->limit = 0;
    const auto voice = test.start(test.client(LaneClass::Speech), {"voice", 1});
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    test.clock->time = 800;
    test.sink->limit = 1;

    SUBCASE("an append slot inside the uncertainty window is reserved for the timed mix")
    {
        REQUIRE(test.domain.publish(lease, timed.key, {0, 1, 0, 1000, epoch}) == Error::None);
        test.sink->physical = {PresentationQuality::Estimated, 7, 800, 8, {900, 1150}, 16, 16};
        test.domain.pump();
        CHECK(test.sink->samples == std::vector<int16_t>{300});
        CHECK(test.status(timed.key).skipped_frames == 0);
        const auto receipt = test.domain.timed_span_result(lease, timed.key, 0);
        REQUIRE(receipt);
        CHECK(receipt->first_slot == 9);
    }
    SUBCASE("a stale prefix write leaves both contributors untouched")
    {
        REQUIRE(test.domain.publish(lease, timed.key, {0, 1, 0, 1250, epoch}) == Error::None);
        test.sink->physical = {PresentationQuality::Estimated, 7, 800, 8, {900, 1000}, 16, 16};
        test.sink->stale_offer = true;
        test.domain.pump();
        CHECK(test.sink->samples.empty());
        CHECK(test.status(voice).submitted_frames == 0);
        test.sink->stale_offer = false;
        test.domain.pump();
        CHECK(test.sink->samples == std::vector<int16_t>{100});
        CHECK(test.status(voice).submitted_frames == 1);
        CHECK(test.status(timed.key).submitted_frames == 0);
        CHECK(test.status(timed.key).skipped_frames == 0);
    }
    SUBCASE("a full queue waits for a fresh clock instead of racing to write speech")
    {
        REQUIRE(test.domain.publish(lease, timed.key, {0, 1, 0, 1000, epoch}) == Error::None);
        test.sink->physical = {PresentationQuality::Estimated, 7, 800, 8, {1000, 1150}, 0};
        test.domain.pump();
        CHECK(test.sink->samples.empty());
        CHECK(test.status(voice).submitted_frames == 0);
        CHECK(test.status(timed.key).submitted_frames == 0);
    }
}

TEST_CASE("compatible PCM cannot take a due timed slot during a worker delay")
{
    constexpr std::array<int16_t, 4> narration{200, 210, 220, 230};
    constexpr std::array<int16_t, 4> speech{100, 100, 100, 100};
    ChunkedInput delayed{{8000, 1}, narration, 1, 0};
    const PcmMemory notification{{8000, 1}, speech};
    const std::array adapters{chunked_pcm(delayed), memory_pcm_producer(notification)};
    Fixture test(transport_config(), adapters);
    const auto lease = hold_route(test, test.client(), ReservationPolicy::AllowSpeech);
    const auto media = test.domain.prepare_timed(lease, {});
    REQUIRE(media.error == Error::None);
    test.sink->limit = 0;
    const auto voice = test.start(test.client(LaneClass::Speech), {"voice", 1});
    test.tick();
    test.tick();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    REQUIRE(test.domain.publish(lease, media.key, {0, 1, 0, 1000, epoch}) == Error::None);
    test.sink->limit = 1;
    test.clock->time = 900;
    SUBCASE("both clocks leave the first timed slot available")
    {
        test.sink->physical = {PresentationQuality::Estimated, 7, 900, 8, {1000, 1000}, 4};
        test.domain.pump();
        CHECK(test.sink->samples.empty());
        CHECK(test.status(voice).submitted_frames == 0);
        delayed.available = narration.size();
        test.tick();
        CHECK(test.sink->samples == std::vector<int16_t>{300});
        CHECK(test.status(media.key).skipped_frames == 0);
    }
    SUBCASE("a tentative fully late span cannot authorize a speech write")
    {
        delayed.available = narration.size();
        test.runtime->step_all();
        test.sink->physical = {PresentationQuality::Estimated, 7, 900, 8, {1125, 1250}, 4};
        test.tick();
        CHECK(test.sink->samples.empty());
        CHECK(test.status(voice).submitted_frames == 0);
        CHECK(test.status(media.key).skipped_frames == 0);
        CHECK_FALSE(test.domain.timed_span_result(lease, media.key, 0));
        physical_slot(test, 1250, 10);
        const auto result = test.domain.timed_span_result(lease, media.key, 0);
        REQUIRE(result);
        CHECK(result->skipped_frames == 1);
        CHECK(result->submitted_frames == 0);
        CHECK_FALSE(result->fence);
    }
}

TEST_CASE("full presentation ledger does not replace a ready timed mix with speech")
{
    std::array<int16_t, 100> narration{};
    std::array<int16_t, 100> speech{};
    narration.fill(200);
    speech.fill(100);
    const PcmMemory media{{8000, 1}, narration};
    const PcmMemory notice{{8000, 1}, speech};
    const std::array adapters{memory_pcm_producer(media), memory_pcm_producer(notice)};
    auto settings = transport_config();
    settings.prebuffer = 20000;
    settings.media.resources.psram = 1024;
    settings.speech.resources.psram = 1024;
    Fixture test(settings, adapters);
    const auto lease = hold_route(test, test.client(), ReservationPolicy::AllowSpeech);
    const auto timed = test.domain.prepare_timed(lease, {});
    REQUIRE(timed.error == Error::None);
    test.sink->limit = 0;
    const auto voice = test.start(test.client(LaneClass::Speech), {"voice", 1});
    test.tick();
    test.tick();
    for (unsigned step = 0; step < 120; ++step)
        test.runtime->step_all();
    const auto epoch = test.domain.transport_status(lease).route_epoch;
    test.sink->limit = 1;
    const auto at_slot = [&](Tick time, uint64_t slot) {
        test.clock->time = time;
        test.sink->physical = {PresentationQuality::Exact, slot, time, slot, {time, time}, 1};
        test.domain.pump();
    };
    for (uint64_t frame = 0; frame < 32; ++frame)
    {
        const Tick begin = frame * 250;
        REQUIRE(test.domain.publish(lease, timed.key,
            {frame, frame + 1, begin, 1000 + begin, epoch}) == Error::None);
        at_slot(1000 + begin, frame * 2);
        at_slot(1125 + begin, frame * 2 + 1);
    }
    REQUIRE(test.sink->samples.size() == 64);
    CHECK(test.status(timed.key).submitted_frames == 32);
    CHECK(test.status(voice).submitted_frames == 64);
    REQUIRE(test.domain.publish(lease, timed.key, {32, 33, 8000, 9000, epoch}) == Error::None);
    at_slot(9000, 64);
    CHECK(test.sink->samples.size() == 64);
    CHECK(test.status(timed.key).skipped_frames == 0);
    test.sink->observation = {PresentationQuality::Exact, 64, 64};
    test.domain.pump();
    REQUIRE(test.sink->samples.size() == 65);
    CHECK(test.sink->samples.back() == 300);
    CHECK(test.status(timed.key).submitted_frames == 33);
    CHECK(test.status(timed.key).skipped_frames == 0);
}


} // namespace
