#pragma once

#include <atomic>

#include <esp_log.h>

/**
 * @brief Drops log lines while it exists, for a console command that sends data over the port they use.
 * What the command itself writes to stdout still goes out.
 */
class LogMute
{
public:
    LogMute();
    ~LogMute();

    LogMute(const LogMute &) = delete;
    LogMute &operator=(const LogMute &) = delete;

    static bool isActive() { return active_; }

private:
    static inline std::atomic<bool> active_{false};

    vprintf_like_t log_output_;
};
