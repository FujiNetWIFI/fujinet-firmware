#include "BackgroundJob.h"

#ifdef ESP_PLATFORM
#include "../../include/debug.h"
#include "freertos/task.h"
#else
#include <chrono>
#endif

#ifdef ESP_PLATFORM

namespace
{
// 6.4 KB measured for an image conversion.
constexpr uint32_t WORKER_STACK_BYTES = 8192;
constexpr UBaseType_t WORKER_PRIORITY = 5;
// The bus loop busy-loops on core 1 at a higher priority.
constexpr BaseType_t WORKER_CORE = 0;
} // namespace

void BackgroundJob::run(void *arg)
{
    auto *worker = static_cast<BackgroundJob *>(arg);
    worker->_job();
    Debug_printv("%s least free stack[%u]", worker->_name,
                 static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    // Last touch of worker: join() may let it be freed once it sees this.
    xSemaphoreGive(worker->_done);
    vTaskDelete(nullptr);
}

BackgroundJob::~BackgroundJob()
{
    join();
    if (_done != nullptr)
        vSemaphoreDelete(_done);
}

error_is_true BackgroundJob::start(std::function<void()> job)
{
    if (_joinable)
        RETURN_ERROR_AS_TRUE();
    if (_done == nullptr)
        _done = xSemaphoreCreateBinary();
    if (_done == nullptr)
        RETURN_ERROR_AS_TRUE();

    _job = std::move(job);
    if (xTaskCreatePinnedToCore(run, _name, WORKER_STACK_BYTES, this, WORKER_PRIORITY,
                                nullptr, WORKER_CORE) != pdPASS)
    {
        _job = nullptr;
        RETURN_ERROR_AS_TRUE();
    }
    _joinable = true;
    RETURN_SUCCESS_AS_FALSE();
}

void BackgroundJob::join()
{
    if (!_joinable)
        return;
    xSemaphoreTake(_done, portMAX_DELAY);
    _joinable = false;
    _job = nullptr;
}

void BackgroundJob::sleepMilliseconds(unsigned milliseconds)
{ vTaskDelay(pdMS_TO_TICKS(milliseconds)); }

#else

BackgroundJob::~BackgroundJob() { join(); }

error_is_true BackgroundJob::start(std::function<void()> job)
{
    if (_thread.joinable())
        RETURN_ERROR_AS_TRUE();
    _thread = std::thread(std::move(job));
    RETURN_SUCCESS_AS_FALSE();
}

void BackgroundJob::join()
{
    if (_thread.joinable())
        _thread.join();
}

void BackgroundJob::sleepMilliseconds(unsigned milliseconds)
{ std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds)); }

#endif
