#ifndef FUJINET_AUDIO_MUTEX_H
#define FUJINET_AUDIO_MUTEX_H

#include <cstdlib>
#include <mutex>

#include "AudioTypes.h"

#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#endif

namespace audio::detail
{
class Mutex
{
public:
    Mutex() = default;
    Mutex(const Mutex &) = delete;
    Mutex &operator=(const Mutex &) = delete;

#ifdef ESP_PLATFORM
    ~Mutex()
    {
        if (_handle)
            vSemaphoreDelete(_handle);
    }

    Error initialize() noexcept
    {
        _handle = xSemaphoreCreateMutexStatic(&_storage);
        return _handle ? Error::None : Error::Allocation;
    }
    void lock() noexcept
    {
        if (xSemaphoreTake(_handle, portMAX_DELAY) != pdTRUE)
            std::abort();
    }
    void unlock() noexcept
    {
        if (xSemaphoreGive(_handle) != pdTRUE)
            std::abort();
    }

private:
    StaticSemaphore_t _storage{};
    SemaphoreHandle_t _handle = nullptr;
#else
    Error initialize() noexcept { return Error::None; }
    void lock() { _mutex.lock(); }
    void unlock() { _mutex.unlock(); }

private:
    std::mutex _mutex;
#endif
};
} // namespace audio::detail
#endif
