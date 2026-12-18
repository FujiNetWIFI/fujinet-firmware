#ifndef PARSERWORKER_H
#define PARSERWORKER_H

#include "global_types.h"

#include <functional>

#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#else
#include <thread>
#endif

// Runs one function in the background, for a parser whose job outlasts a bus command.
class ParserWorker
{
public:
    ParserWorker() = default;
    ~ParserWorker();
    ParserWorker(const ParserWorker &) = delete;
    ParserWorker &operator=(const ParserWorker &) = delete;

    // Error if one is already running or no thread could be made; the function then never
    // runs.
    error_is_true start(std::function<void()> job);

    // Waits for the function to return. Does nothing if none is running.
    void join();

    static void sleepMilliseconds(unsigned milliseconds);

private:
#ifdef ESP_PLATFORM
    static void run(void *arg);

    std::function<void()> _job;
    SemaphoreHandle_t _done = nullptr;
    bool _joinable = false;
#else
    std::thread _thread;
#endif
};

#endif /* PARSERWORKER_H */
