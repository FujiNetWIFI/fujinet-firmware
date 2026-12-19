#ifndef ESP_PLATFORM

#include "AudioRuntime.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <new>
#include <thread>

namespace audio
{
namespace
{
class HostClock final : public Clock
{
public:
    Tick now() const noexcept override
    {
        using namespace std::chrono;
        return static_cast<Tick>(
            duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
    }
};

class HostRuntime final : public Runtime
{
public:
    explicit HostRuntime(std::span<const WorkerProfile> profile) : _count(profile.size())
    {
        std::ranges::copy(profile, _profiles.begin());
    }

    ~HostRuntime() override
    {
        for (const auto &slot : _slots)
            if (slot.thread.joinable())
                std::abort();
    }

    size_t standing_internal_bytes() const noexcept override { return sizeof(*this); }
    void *allocate_control(size_t bytes) noexcept override
    {
        return ::operator new(bytes, std::nothrow);
    }
    void release_control(void *allocation) noexcept override { ::operator delete(allocation); }
    size_t capacity() const noexcept override { return _count; }
    WorkerProfile worker_profile(size_t index) const noexcept override { return _profiles[index]; }
    int16_t *allocate_samples(size_t count) noexcept override
    {
        return new (std::nothrow) int16_t[count];
    }
    void release_samples(int16_t *samples) noexcept override { delete[] samples; }

    Error launch(size_t index, uint64_t invocation, Work &work) noexcept override
    {
        auto &slot = _slots[index];
        std::lock_guard guard(slot.lock);
        if (slot.thread.joinable())
            return Error::Busy;
        slot.invocation = invocation;
        slot.finished = false;
        slot.notified = false;
        try
        {
            slot.thread = std::thread([&slot, &work] {
                while (true)
                {
                    const auto step = work.step();
                    if (step == Step::Done)
                        break;
                    if (step == Step::Wait)
                    {
                        std::unique_lock guard(slot.lock);
                        // Adapters can return WouldBlock without a readiness notification.
                        slot.wake.wait_for(guard, std::chrono::milliseconds(2),
                                           [&slot] { return slot.notified; });
                        slot.notified = false;
                    }
                }
                std::lock_guard guard(slot.lock);
                slot.finished = true;
            });
        } catch (const std::bad_alloc &)
        {
            return Error::Allocation;
        } catch (const std::system_error &)
        {
            return Error::Worker;
        }
        return Error::None;
    }

    void wake(size_t index) noexcept override
    {
        auto &slot = _slots[index];
        {
            std::lock_guard guard(slot.lock);
            slot.notified = true;
        }
        slot.wake.notify_one();
    }

    success_is_true reap(size_t index, uint64_t invocation) noexcept override
    {
        auto &slot = _slots[index];
        {
            std::lock_guard guard(slot.lock);
            if (slot.invocation != invocation || !slot.finished || !slot.thread.joinable())
                RETURN_ERROR_AS_FALSE();
        }
        slot.thread.join();
        RETURN_SUCCESS_AS_TRUE();
    }

private:
    struct Slot
    {
        std::mutex lock;
        std::condition_variable wake;
        std::thread thread;
        uint64_t invocation = 0;
        bool notified = false;
        bool finished = false;
    };

    std::array<Slot, max_workers> _slots;
    std::array<WorkerProfile, max_workers> _profiles{};
    size_t _count;
};
} // namespace

std::unique_ptr<Clock> make_native_clock() noexcept
{
    return std::unique_ptr<Clock>(new (std::nothrow) HostClock());
}

std::unique_ptr<Runtime> make_native_runtime(size_t slots, size_t) noexcept
{
    if (slots > max_workers)
        return {};
    const std::array<WorkerProfile, max_workers> profile{};
    return make_native_runtime(std::span(profile).first(slots));
}

std::unique_ptr<Runtime> make_native_runtime(std::span<const WorkerProfile> profile) noexcept
{
    if (profile.empty() || profile.size() > max_workers)
        return {};
    try
    {
        return std::unique_ptr<Runtime>(new (std::nothrow) HostRuntime(profile));
    } catch (const std::system_error &)
    {
        return {};
    }
}
} // namespace audio

#endif
