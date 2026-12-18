#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "AudioService.h"

#include <algorithm>
#include <barrier>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>

namespace
{
using namespace audio;
using namespace std::chrono_literals;
constexpr Format pcm{22050, 1};
constexpr std::array profiled_workers{
    WorkerProfile{32768, WorkerUse::Media}, WorkerProfile{8192, WorkerUse::Media}};

class ControlledClock final : public Clock
{
public:
    Tick now() const noexcept override { return time.load(); }
    std::atomic<Tick> time{1};
};

class TestSink final : public Sink
{
public:
    SinkOpen open(Format requested, const Operation &) noexcept override
    {
        return {Error::None, requested};
    }
    SinkWrite write(ConstPcmBuffer input, const Operation &) noexcept override
    {
        const auto frames = input.samples.size() / input.format.channels;
        mixed_frames += std::count(input.samples.begin(), input.samples.end(), 2);
        accepted_frames += frames;
        return {frames, WriteKind::Progress};
    }
    SinkClose close(const Operation &) noexcept override { return SinkClose::Quiet; }

    size_t accepted_frames = 0;
    size_t mixed_frames = 0;
};

struct Gate
{
    std::mutex lock;
    std::condition_variable wake;
    bool entered = false;
    bool released = false;
    std::atomic<unsigned> destroyed{0};
    std::atomic<unsigned> blocked_destroyed{0};
    std::atomic<size_t> generated_frames{0};

    void block() noexcept
    {
        std::unique_lock guard(lock);
        entered = true;
        wake.notify_all();
        wake.wait(guard, [this] { return released; });
    }

    bool wait_until_entered() noexcept
    {
        std::unique_lock guard(lock);
        return wake.wait_for(guard, 3s, [this] { return entered; });
    }

    void release() noexcept
    {
        {
            std::lock_guard guard(lock);
            released = true;
        }
        wake.notify_all();
    }
};

class ThreadProducer final : public PcmProducer
{
public:
    explicit ThreadProducer(Gate &gate) noexcept : _gate(gate) {}
    ~ThreadProducer() override
    {
        ++_gate.destroyed;
        if (_blocks)
            ++_gate.blocked_destroyed;
    }

    ProducerOpen open(std::string_view locator, const Operation &) noexcept override
    {
        _block_read = locator == "read";
        _blocks = _block_read || locator == "open";
        if (locator == "fast" || locator == "slow")
        {
            _remaining = 20;
            _chunk = locator == "fast" ? 3 : 2;
            _delay_first_read = locator == "slow";
        }
        if (locator == "open")
            _gate.block();
        return {Error::None, pcm, {}};
    }
    Transfer read(PcmBuffer buffer, const Operation &operation) noexcept override
    {
        if (_block_read || _delay_first_read)
        {
            _gate.block();
            _delay_first_read = false;
        }
        if (operation.cancelled())
            return {Flow::Cancelled, 0, Error::None, {}};
        const auto frames = std::min({buffer.samples.size(), _remaining, _chunk});
        if (!frames)
            return {Flow::End};
        if (_remaining != SIZE_MAX)
            _remaining -= frames;
        std::fill_n(buffer.samples.begin(), frames, 1);
        _gate.generated_frames += frames;
        return {Flow::Data, frames, Error::None, {}};
    }

private:
    Gate &_gate;
    bool _block_read = false;
    bool _blocks = false;
    bool _delay_first_read = false;
    size_t _remaining = SIZE_MAX;
    size_t _chunk = SIZE_MAX;
};

std::unique_ptr<PcmProducer> make_producer(const void *context) noexcept
{
    return std::unique_ptr<PcmProducer>(
        new (std::nothrow) ThreadProducer(**static_cast<Gate *const *>(context)));
}

template <typename Ready>
bool run_until(Domain &domain, Ready ready)
{
    const auto watchdog = std::chrono::steady_clock::now() + 3s;
    do
    {
        domain.pump();
        if (ready())
            return true;
        std::this_thread::yield();
    } while (std::chrono::steady_clock::now() < watchdog);
    return false;
}

struct ThreadFixture
{
    Gate gate;
    Gate *context = &gate;
    std::array<ProducerAdapter, 1> factories{{{{0, 0, 4, 0, 0, 1}, make_producer, &context}}};
    ControlledClock *clock;
    TestSink *sink = new TestSink();
    Domain domain;
    Service service{domain};
    Admin owner = domain.authority();

    explicit ThreadFixture(bool realtime = false)
        : clock(realtime ? nullptr : new ControlledClock()),
          domain(1, {{2, {2, 0, 4096, 0, 0, 12}}, {}, ticks_per_second, ticks_per_second,
                     realtime ? ticks_per_second : Tick{100}, ticks_per_second,
                     pcm, 8, 65536}, {{}, {}, factories}, make_native_runtime(profiled_workers),
                 clock ? std::unique_ptr<Clock>(clock) : make_native_clock(),
                 std::unique_ptr<Sink>(sink))
    {
        REQUIRE(domain.initialization() == Error::None);
    }

    ~ThreadFixture()
    {
        gate.release();
        CHECK(domain.request_shutdown(owner) == Error::None);
        CHECK(run_until(domain, [&] { return domain.shutdown() == Shutdown::Complete; }));
        CHECK(domain.usage().media.sessions == 0);
    }
    Client client()
    {
        const auto registration = domain.register_client(owner, LaneClass::Media);
        REQUIRE(registration.error == Error::None);
        return registration.client;
    }
};

TEST_CASE("native workers isolate blocked jobs and outlive a closed facade safely")
{
    for (const auto phase : {"open", "read"})
    {
        ThreadFixture f;
        const auto a = f.client();
        const auto b = f.client();
        const auto blocked = f.service.play(a, {phase, 0, {}, StreamUse::Finite});
        REQUIRE(blocked.error == Error::None);
        f.domain.pump();
        REQUIRE(f.gate.wait_until_entered());

        const auto other = f.service.play(b, {});
        REQUIRE(other.error == Error::None);
        REQUIRE(run_until(f.domain, [&] { return f.gate.generated_frames.load() >= 24; }));
        f.domain.pump();
        CHECK(f.sink->accepted_frames == 0);
        f.clock->time += 30000;
        REQUIRE(run_until(f.domain, [&] {
            return f.service.status(other.key, b).status.submitted_frames >= 8;
        }));
        REQUIRE(f.service.stop(blocked.key, a) == Error::None);
        f.clock->time += 101;
        f.domain.pump();
        CHECK(f.service.status(blocked.key, a).status.cleanup == Cleanup::Quarantined);
        CHECK(f.gate.blocked_destroyed.load() == 0);
        CHECK(f.domain.usage().media.sessions == 2);
        CHECK(f.domain.request_shutdown(f.owner) == Error::None);
        f.service.close();
        CHECK(f.domain.shutdown() == Shutdown::Quarantined);
        f.gate.release();
        REQUIRE(
            run_until(f.domain, [&] { return f.domain.shutdown() == Shutdown::Complete; }));
        CHECK(f.gate.destroyed.load() == 2);
        CHECK(f.gate.blocked_destroyed.load() == 1);
        CHECK(f.domain.usage().media.resources.psram == 0);
    }
}

TEST_CASE("native workers align two 20-frame clips despite staggered execution")
{
    ThreadFixture f;
    const auto fast = f.client();
    const auto slow = f.client();
    const auto first = f.service.play(fast, {"fast"});
    const auto second = f.service.play(slow, {"slow"});
    REQUIRE(first.error == Error::None);
    REQUIRE(second.error == Error::None);
    f.domain.pump();
    REQUIRE(f.gate.wait_until_entered());
    REQUIRE(run_until(f.domain, [&] { return f.gate.generated_frames.load() == 20; }));
    CHECK(f.sink->accepted_frames == 0);
    f.gate.release();
    for (const size_t target : {8, 16, 20})
    {
        REQUIRE(run_until(f.domain, [&] { return f.sink->accepted_frames >= target; }));
        CHECK(f.sink->accepted_frames == target);
        CHECK(f.sink->mixed_frames == target);
        f.clock->time += (8 * ticks_per_second + pcm.rate - 1) / pcm.rate;
    }
    REQUIRE(run_until(f.domain, [&] {
        return f.service.status(first.key, fast).status.terminal == Terminal::Completed &&
               f.service.status(second.key, slow).status.terminal == Terminal::Completed;
    }));
    CHECK(f.domain.route_status().accepted_frames == 20);
}

TEST_CASE("native concurrent replacement reuses one mixed slot while the other stays active")
{
    ThreadFixture f(true);
    const auto owner = f.client();
    const auto listener = f.client();
    auto current = f.service.play(owner, {});
    const auto continuous = f.service.play(listener, {});
    REQUIRE(current.error == Error::None);
    REQUIRE(continuous.error == Error::None);
    REQUIRE(run_until(f.domain, [&] {
        return f.service.status(current.key, owner).status.submitted_frames >= 8 &&
               f.service.status(continuous.key, listener).status.submitted_frames >= 8;
    }));
    const auto initial_frames = f.service.status(continuous.key, listener).status.submitted_frames;

    for (int iteration = 0; iteration < 75; ++iteration)
    {
        REQUIRE(run_until(f.domain, [&] {
            return f.service.status(current.key, owner).status.submitted_frames != 0;
        }));
        Admission a, b;
        std::barrier start(3);
        const Key old = current.key;
        std::thread first([&] {
            start.arrive_and_wait();
            a = f.service.replace(old, owner, {});
        });
        std::thread second([&] {
            start.arrive_and_wait();
            b = f.service.replace(old, owner, {});
        });
        start.arrive_and_wait();
        f.domain.pump();
        first.join();
        second.join();
        const bool first_won = a.error == Error::None;
        CHECK((first_won ? b.error : a.error) == Error::Stale);
        current = first_won ? a : b;
        CHECK(current.key.generation == old.generation + 1);
        REQUIRE(run_until(f.domain, [&] {
            return f.service.status(old, owner).status.terminal.has_value();
        }));
        CHECK(f.service.status(old, owner).status.terminal == Terminal::Replaced);
        CHECK(f.domain.usage().media.sessions == 2);
    }

    REQUIRE(run_until(f.domain, [&] {
        return f.service.status(current.key, owner).status.submitted_frames != 0;
    }));
    CHECK(f.service.pause(current.key, owner) == Error::None);
    CHECK(f.service.stop(current.key, owner) == Error::None);
    REQUIRE(run_until(f.domain, [&] { return f.domain.usage().media.sessions == 1; }));
    const auto surviving = f.service.status(continuous.key, listener).status;
    CHECK(surviving.state == State::Running);
    CHECK(surviving.submitted_frames > initial_frames);
    CHECK(f.service.stop(continuous.key, listener) == Error::None);
    REQUIRE(run_until(f.domain, [&] { return f.domain.usage().media.sessions == 0; }));
    CHECK(f.gate.destroyed.load() == 77);
}
} // namespace

TEST_CASE("closing a service detaches concurrent callers before domain destruction")
{
    auto runtime = make_native_runtime(1);
    auto clock = std::make_unique<ControlledClock>();
    auto sink = std::make_unique<TestSink>();
    const Config config{
        .media = {1, {1, 0, 4096, 0, 0, 8}},
        .startup_timeout = 1000, .read_timeout = 1000,
        .retire_timeout = 1000, .sink_timeout = 1000,
        .output = pcm, .block_frames = 8,
        .standing_internal_budget = SIZE_MAX
    };
    auto domain = std::make_unique<Domain>(1, config, Adapters{}, std::move(runtime),
                                           std::move(clock), std::move(sink));
    REQUIRE(domain->initialization() == Error::None);
    const auto client = domain->register_client(domain->authority(), LaneClass::Media);
    REQUIRE(client.error == Error::None);
    Service service(*domain);
    std::barrier started(2);
    std::atomic<bool> detached{false};
    std::jthread caller([&] {
        started.arrive_and_wait();
        while (service.play(client.client, {}).error != Error::Closed)
            std::this_thread::yield();
        detached = true;
    });
    started.arrive_and_wait();
    service.close();
    domain.reset();
    caller.join();
    CHECK(detached.load());
    CHECK(service.play(client.client, {}).error == Error::Closed);
}
