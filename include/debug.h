#ifndef _DEBUG_H_
#define _DEBUG_H_

#include <string>

#include "ansi_codes.h"

// __PLATFORMIO_BUILD_DEBUG__ is set when build_type is set to debug in platformio.ini
// __PC_BUILD_DEBUG__ is set when build_type is set Debug in in fujinet_pc.cmake
// DBUG2 is set to enable monitor messages for a release build
//       in platformio.ini for ESP build, in fujinet_pc.cmake for PC build
#if defined(__PLATFORMIO_BUILD_DEBUG__) || defined(__PC_BUILD_DEBUG__) || defined(DBUG2)
#define DEBUG
#endif

#ifdef UNIT_TESTS
#undef DEBUG
#endif

/*
  Debugging Macros
*/
#ifdef DEBUG
#ifdef ESP_PLATFORM
    // Use FujiNet debug serial output, also with ENABLE_CONSOLE: Console has no print methods
    #include "../lib/hardware/ESP32UARTChannel.h"
    #define Serial fnDebugConsole

#ifdef ENABLE_CONSOLE
    // Console commands that send data over the debug port mute the debug output
    #include "../lib/console/LogMute.h"
    #define Debug_unmuted(...) do { if (!LogMute::isActive()) { __VA_ARGS__; } } while (0)
#else
    #define Debug_unmuted(...) __VA_ARGS__
#endif // ENABLE_CONSOLE

#if defined( PINMAP_RS232_S3 ) || defined( PINMAP_LYNX_S3 )
    // ::printf, because inside an IOChannel subclass a bare printf is the
    // channel's own and would send the message out of the serial port.
    #define Debug_print(...) Debug_unmuted(::printf( __VA_ARGS__ ))
    #define Debug_printf(...) Debug_unmuted(::printf( __VA_ARGS__ ))
    #define Debug_println(...) do { Debug_unmuted(::printf(__VA_ARGS__)); Debug_unmuted(::printf("\n")); } while (0)
    #define Debug_printv(format, ...) {Debug_unmuted(::printf( ANSI_YELLOW "[%s:%u] %s(): " ANSI_GREEN_BOLD format ANSI_RESET "\r\n", __FILE__, __LINE__, __FUNCTION__, ##__VA_ARGS__));}
    #define Debug_memory() {Debug_printv("Heap[%lu] Low[%lu] Task[%u]", esp_get_free_heap_size(), esp_get_free_internal_heap_size(), uxTaskGetStackHighWaterMark(NULL));}
#else
    #define Debug_print(...) Debug_unmuted(Serial.print( __VA_ARGS__ ))
    #define Debug_printf(...) Debug_unmuted(Serial.printf( __VA_ARGS__ ))
    #define Debug_println(...) Debug_unmuted(Serial.println( __VA_ARGS__ ))
    #define Debug_printv(format, ...) {Debug_unmuted(Serial.printf( ANSI_YELLOW "[%s:%u] %s(): " ANSI_GREEN_BOLD format ANSI_RESET "\r\n", __FILE__, __LINE__, __FUNCTION__, ##__VA_ARGS__));}
#endif // PINMAP_RS232_S3

    #define HEAP_CHECK(x) Debug_printf("HEAP CHECK %s " x "\r\n", heap_caps_check_integrity_all(true) ? "PASSED":"FAILED")
#else // ! ESP_PLATFORM
    // Use util_debug_printf() helper function
    #include <utils.h>

    #define Debug_print(...) util_debug_printf(nullptr, __VA_ARGS__)
    #define Debug_printf(...) util_debug_printf(__VA_ARGS__)
    #define Debug_println(...) util_debug_printf("%s\r\n", __VA_ARGS__)
    #define Debug_printv(format, ...) {util_debug_printf( ANSI_YELLOW "[%s:%u] %s(): " ANSI_GREEN_BOLD format ANSI_RESET "\r\n", __FILE__, __LINE__, __FUNCTION__, ##__VA_ARGS__);}

    #define HEAP_CHECK(x) Debug_printf("HEAP CHECK %s " x "\r\n", heap_caps_check_integrity_all(true) ? "PASSED":"FAILED")
#endif // ESP_PLATFORM

#ifndef Debug_memory
    #ifdef ESP_PLATFORM
        #include <esp_heap_caps.h>
        #define Debug_memory() Debug_printf("Free heap: %u bytes (min free: %u bytes)\r\n", \
                                            (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL), \
                                            (unsigned) heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL))
    #else
        #define Debug_memory()
    #endif // ESP_PLATFORM
#endif // Debug_memory
#endif // DEBUG

#ifndef DEBUG
    #define Debug_print(...)
    #define Debug_printf(...)
    #define Debug_println(...)
    #define Debug_printv(format, ...)

    #define Debug_memory()
    #define HEAP_CHECK(x)
#endif // !DEBUG

#endif // _DEBUG_H_
