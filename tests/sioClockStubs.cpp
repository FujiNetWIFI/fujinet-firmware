// A clock that never moves, for the sioDisk tests that don't time the drive.

#include "fnSystem.h"

SystemManager fnSystem;
SystemManager::SystemManager() {}
uint64_t SystemManager::micros() { return 0; }
void SystemManager::delay_microseconds(uint32_t) {}
