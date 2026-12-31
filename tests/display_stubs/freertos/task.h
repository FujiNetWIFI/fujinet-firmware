#pragma once

// The tests call DisplayLEDs::service() themselves, so no task runs.
inline void vTaskDelay(TickType_t) {}
inline int xTaskCreatePinnedToCore(void (*)(void *), const char *, int, void *, int, void *, int)
{
    return pdPASS;
}
