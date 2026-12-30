#ifndef BACKGROUNDJOB_H
#define BACKGROUNDJOB_H

#include "global_types.h"

#include <functional>

#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#else
#include <thread>
#endif

// Runs one function in the background, for work that outlasts the bus command or web request it
// belongs to.
class BackgroundJob
{
public:
    // name is what the task is called in FreeRTOS's lists
    explicit BackgroundJob(const char *name) : _name(name) {}
    ~BackgroundJob();
    BackgroundJob(const BackgroundJob &) = delete;
    BackgroundJob &operator=(const BackgroundJob &) = delete;

    // Error if one is already running or no thread could be made; the function then never
    // runs.
    error_is_true start(std::function<void()> job);

    // Waits for the function to return. Does nothing if none is running.
    void join();

    static void sleepMilliseconds(unsigned milliseconds);

private:
    const char *_name;
#ifdef ESP_PLATFORM
    static void run(void *arg);

    std::function<void()> _job;
    SemaphoreHandle_t _done = nullptr;
    bool _joinable = false;
#else
    std::thread _thread;
#endif
};

#endif /* BACKGROUNDJOB_H */
