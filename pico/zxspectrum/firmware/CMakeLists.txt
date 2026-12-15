cmake_minimum_required(VERSION 3.13)

set(FUJI_DEFAULT_BOARD fujizx_rp2354b)
include(${CMAKE_CURRENT_LIST_DIR}/../../common/cmake/fujicart_pre.cmake)

project(fujizx C CXX ASM)

pico_sdk_init()

# Everything runs from SRAM: core1 can never take an XIP miss, and the flash
# is free for the image store. CORE1 is checked after the link.
fujicart_firmware(${PROJECT_NAME}
    USB_PRODUCT "FujiNet ZX Spectrum Card"
    SOURCES
        src/main.c
        src/zx_service.c
        src/fujinet.c
        ${FUJI_COMMON}/src/fuji_store.c
        ${FUJI_COMMON}/usb/usb_descriptors.c
        ${FUJI_COMMON}/src/fujibus.c
        ${FUJI_COMMON}/src/fujibus_usb.c
        ${FUJI_COMMON}/src/fujimail.c
        ${FUJI_COMMON}/src/fuji_cfg.c
        ${FUJI_COMMON}/src/fuji_port.c
        ${FUJI_COMMON}/src/fuji_watchdog.c
    LIBRARIES hardware_pwm hardware_flash hardware_sync
    COPY_TO_RAM
    OPTIMIZE -O2
    CORE1 zx_core1_main zx_bus zx_ring zx_arena
    CORE1_NO_CALLS
)
# pico/roms/ has no CONFIG for this card: unless FUJI_CONFIG_ROM names one, it serves 4K of
# FFh, which the FujiNet ROM can tell from a CONFIG.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(ZX_NO_CONFIG ${CMAKE_CURRENT_BINARY_DIR}/noconfig.bin)
add_custom_command(OUTPUT ${ZX_NO_CONFIG}
    COMMAND ${Python3_EXECUTABLE} -c "import sys; open(sys.argv[1], 'wb').write(b'\\xff' * 4096)"
            ${ZX_NO_CONFIG}
    VERBATIM)
fujicart_configrom(${PROJECT_NAME} ROM ${ZX_NO_CONFIG} CHECKS --blocks 4096)

