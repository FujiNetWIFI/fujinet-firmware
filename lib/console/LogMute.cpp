#include "LogMute.h"

#include <cstdarg>
#include <cstdio>

static int drop_log(const char *, va_list)
{
    return 0;
}

LogMute::LogMute() : log_output_(esp_log_set_vprintf(drop_log))
{
    active_ = true;
}

LogMute::~LogMute()
{
    // The last reply has to be out before the next log line
    fflush(stdout);
    active_ = false;
    esp_log_set_vprintf(log_output_);
}
