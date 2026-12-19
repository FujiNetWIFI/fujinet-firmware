#ifndef FUJINET_TEST_AUDIO_MANUAL_RUNTIME_H
#define FUJINET_TEST_AUDIO_MANUAL_RUNTIME_H

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <functional>
#include <new>

#include "AudioRuntime.h"

namespace audio::test
{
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
} // namespace audio::test

#endif
