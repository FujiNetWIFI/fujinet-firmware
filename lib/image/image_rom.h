#ifndef IMAGE_ROM_H
#define IMAGE_ROM_H

// TJpgDec and miniz's tinfl: the chip's ROM copies on the ESP, vendored copies under
// components_pc/ everywhere else. Both are the same code.
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#if CONFIG_IDF_TARGET_ESP32S3
#include "esp32s3/rom/tjpgd.h"
#else
#include "esp32/rom/tjpgd.h"
#endif
// esp_rom/include/miniz.h in ESP-IDF 5.x, one header for every chip
#include "miniz.h"
#else
#include "tjpgd.h"
#include "miniz.h"
#endif

#endif // IMAGE_ROM_H
