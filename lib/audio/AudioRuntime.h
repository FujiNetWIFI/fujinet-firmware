#ifndef FUJINET_AUDIO_RUNTIME_H
#define FUJINET_AUDIO_RUNTIME_H

#include <memory>

#include "AudioTypes.h"
#include "global_types.h"

namespace audio
{
enum class Step
{
    Again,
    Wait,
    Done
};

enum class WorkerUse
{
    Shared,
    Media,
    Speech
};

struct WorkerProfile
{
    size_t stack_bytes = SIZE_MAX;
    WorkerUse use = WorkerUse::Shared;
};

class Work
{
public:
    virtual ~Work() = default;
    virtual Step step() noexcept = 0;
};

class Runtime
{
public:
    virtual ~Runtime() = default;
    virtual int16_t *allocate_samples(size_t count) noexcept = 0;
    virtual void release_samples(int16_t *samples) noexcept = 0;
    virtual size_t standing_internal_bytes() const noexcept = 0;
    // Domain calls this once, after checking the standing budget.
    virtual Error start() noexcept { return Error::None; }
    virtual void *allocate_control(size_t bytes) noexcept = 0;
    // External control storage is task-only and shares the release function.
    virtual bool external_control() const noexcept { return false; }
    virtual void *allocate_external_control(size_t) noexcept { return nullptr; }
    virtual void release_control(void *allocation) noexcept = 0;
    virtual size_t capacity() const noexcept = 0;
    virtual WorkerProfile worker_profile(size_t) const noexcept { return {}; }
    virtual Error launch(size_t slot, uint64_t invocation, Work &work) noexcept = 0;
    virtual void wake(size_t slot) noexcept = 0;
    // Reap joins or releases a completed invocation. It never waits for adapter work.
    virtual success_is_true reap(size_t slot, uint64_t invocation) noexcept = 0;
};

std::unique_ptr<Clock> make_native_clock() noexcept;
constexpr size_t default_worker_stack_bytes = 4096;
std::unique_ptr<Runtime> make_native_runtime(
    size_t slots, size_t worker_stack_bytes = default_worker_stack_bytes) noexcept;
std::unique_ptr<Runtime> make_native_runtime(std::span<const WorkerProfile> profile) noexcept;
} // namespace audio
#endif
