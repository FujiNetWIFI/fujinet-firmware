// Link-time stand-ins for what MSXDiskImage::create uses beyond the disk code:
// the random source and the flash filesystem's directory listing, which the
// tests never reach.

#include "fnSystem.h"
#include "utils.h"

SystemManager fnSystem;
SystemManager::SystemManager() {}
uint32_t SystemManager::random() { return 0; }

bool util_wildcard_match(const char *, const char *) { return false; }
