#ifdef ESP_PLATFORM

#include "AudioRuntime.h"

#include <algorithm>
#include <cstdlib>
#include <new>

#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace audio
{
namespace
{
constexpr size_t max_worker_stack_bytes = 64 * 1024;
constexpr uint32_t wake_bit = 1;
constexpr uint32_t stop_bit = 2;
constexpr TickType_t poll_ticks = pdMS_TO_TICKS(2) ? pdMS_TO_TICKS(2) : 1;
#ifdef CONFIG_FN_AUDIO_DAC_DEMO
// Keep decoding off the SIO core.
constexpr BaseType_t worker_core = 0;
constexpr UBaseType_t worker_priority = 13;
#else
constexpr BaseType_t worker_core = tskNO_AFFINITY;
constexpr UBaseType_t worker_priority = tskIDLE_PRIORITY + 1;
#endif

class EspClock final : public Clock
{
public:
    Tick now() const noexcept override { return static_cast<Tick>(esp_timer_get_time()); }
};

class EspRuntime final : public Runtime
{
public:
    static std::unique_ptr<Runtime> create(std::span<const WorkerProfile> profile) noexcept
    {
        constexpr auto caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
        auto *storage = heap_caps_malloc(sizeof(EspRuntime), caps);
        if (!storage)
            return {};
        auto *slots = static_cast<Slot *>(heap_caps_malloc(profile.size() * sizeof(Slot), caps));
        if (!slots)
        {
            heap_caps_free(storage);
            return {};
        }
        return std::unique_ptr<Runtime>(::new (storage) EspRuntime(profile, slots));
    }
    static void operator delete(void *allocation) noexcept { heap_caps_free(allocation); }

    ~EspRuntime() override
    {
        for (auto &slot : std::span(_slots, _count))
        {
            if (!slot.task)
                continue;
            if (slot.work.load() || slot.finished.load())
                std::abort();
            xTaskNotify(slot.task, stop_bit, eSetBits);
            // Wait until the parked task has switched out on either core.
            while (eTaskGetState(slot.task) != eSuspended)
                vTaskDelay(1);
            vTaskDelete(slot.task);
        }
        std::destroy_n(_slots, _count);
        heap_caps_free(_slots);
    }

    Error start() noexcept override
    {
        for (size_t index = 0; index < _count; ++index)
        {
            auto &slot = _slots[index];
            const auto stack_bytes = slot.profile.stack_bytes;
            auto *storage = heap_caps_aligned_alloc(portBYTE_ALIGNMENT, stack_bytes,
                                                   MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
            if (!storage)
                return Error::Allocation;
            slot.stack.reset(static_cast<StackType_t *>(storage));
            slot.task = xTaskCreateStaticPinnedToCore(execute, "audio", stack_bytes, &slot,
                                                      worker_priority, slot.stack.get(),
                                                      &slot.control, worker_core);
            if (!slot.task)
                return Error::Worker;
        }
        return Error::None;
    }

    size_t standing_internal_bytes() const noexcept override
    {
        size_t bytes = sizeof(*this) + _count * sizeof(Slot);
        for (size_t index = 0; index < _count; ++index)
            bytes += _slots[index].profile.stack_bytes;
        return bytes;
    }
    void *allocate_control(size_t bytes) noexcept override
    {
        return heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    bool external_control() const noexcept override { return true; }
    void *allocate_external_control(size_t bytes) noexcept override
    {
        return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    void release_control(void *allocation) noexcept override { heap_caps_free(allocation); }
    size_t capacity() const noexcept override { return _count; }
    WorkerProfile worker_profile(size_t index) const noexcept override
    {
        return _slots[index].profile;
    }
    int16_t *allocate_samples(size_t count) noexcept override
    {
        return static_cast<int16_t *>(
            heap_caps_malloc(count * sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    }
    void release_samples(int16_t *samples) noexcept override { heap_caps_free(samples); }

    Error launch(size_t index, uint64_t invocation, Work &work) noexcept override
    {
        auto &slot = _slots[index];
        if (slot.work.load() || slot.finished.load())
            return Error::Busy;
        slot.invocation = invocation;
        slot.work.store(&work);
        wake(index);
        return Error::None;
    }

    void wake(size_t index) noexcept override
    {
        xTaskNotify(_slots[index].task, wake_bit, eSetBits);
    }

    success_is_true reap(size_t index, uint64_t invocation) noexcept override
    {
        auto &slot = _slots[index];
        RETURN_SUCCESS_IF(slot.invocation == invocation && slot.finished.exchange(false));
    }

private:
    struct ReleaseStorage
    {
        void operator()(StackType_t *storage) const noexcept { heap_caps_free(storage); }
    };

    struct Slot
    {
        WorkerProfile profile;
        std::unique_ptr<StackType_t, ReleaseStorage> stack;
        StaticTask_t control{};
        std::atomic<Work *> work{nullptr};
        std::atomic<bool> finished{false};
        TaskHandle_t task = nullptr;
        uint64_t invocation = 0;
    };

    EspRuntime(std::span<const WorkerProfile> profile, Slot *slots) noexcept
        : _slots(slots), _count(profile.size())
    {
        std::uninitialized_value_construct_n(_slots, _count);
        for (size_t index = 0; index < _count; ++index)
            _slots[index].profile = profile[index];
    }

    static void execute(void *context) noexcept
    {
        auto &slot = *static_cast<Slot *>(context);
        while (true)
        {
            auto *work = slot.work.load();
            const auto result = work ? work->step() : Step::Wait;
            if (result == Step::Done)
            {
                slot.work.store(nullptr);
                slot.finished.store(true);
            }
            if (result != Step::Wait)
                continue;
            uint32_t events = 0;
            xTaskNotifyWait(0, UINT32_MAX, &events, work ? poll_ticks : portMAX_DELAY);
            if (events & stop_bit)
                break;
        }
        vTaskSuspend(nullptr);
        std::abort();
    }

    Slot *_slots;
    size_t _count;
};
} // namespace

std::unique_ptr<Clock> make_native_clock() noexcept
{
    return std::unique_ptr<Clock>(new (std::nothrow) EspClock());
}

std::unique_ptr<Runtime> make_native_runtime(size_t slots, size_t worker_stack_bytes) noexcept
{
    if (slots > max_workers)
        return {};
    std::array<WorkerProfile, max_workers> profile;
    profile.fill({worker_stack_bytes, WorkerUse::Shared});
    return make_native_runtime(std::span(profile).first(slots));
}

std::unique_ptr<Runtime> make_native_runtime(std::span<const WorkerProfile> profile) noexcept
{
    if (profile.empty() || profile.size() > max_workers ||
        std::ranges::any_of(profile, [](const WorkerProfile &worker) {
            return worker.stack_bytes < default_worker_stack_bytes ||
                   worker.stack_bytes > max_worker_stack_bytes ||
                   worker.stack_bytes % portBYTE_ALIGNMENT != 0;
        }) ||
        heap_caps_get_total_size(MALLOC_CAP_SPIRAM) == 0)
        return {};
    return EspRuntime::create(profile);
}
} // namespace audio

#endif
