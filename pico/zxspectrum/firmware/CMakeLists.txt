cmake_minimum_required(VERSION 3.13)

set(FUJI_DEFAULT_BOARD fujizx_rp2354b)
include(${CMAKE_CURRENT_LIST_DIR}/../../common/cmake/fujicart_pre.cmake)

project(fujizx C CXX ASM)

pico_sdk_init()

if(PICO_BOARD STREQUAL "fujizx_harlequin")
# Harlequin-FN (boards/fujizx_harlequin.h): the RP also serves the ROM set (64K in SRAM) and
# plays the AY, so core0's code runs from flash; core1, the state it shares and every page it
# serves stay in SRAM (the ROMs with --in-ram), checked after the link.
set(ZX_ROM_PLACE --in-ram)
fujicart_firmware(${PROJECT_NAME}
    USB_PRODUCT "FujiNet ZX Spectrum Card"
    SOURCES
        src/main.c
        src/zx_service.c
        src/zx_snflash.c
        src/zx_w5100.c
        src/zx_ay.c
        src/fujinet.c
        ${FUJI_COMMON}/src/fuji_store.c
        ${FUJI_COMMON}/usb/usb_descriptors.c
        ${FUJI_COMMON}/src/fujibus.c
        ${FUJI_COMMON}/src/fujibus_usb.c
        ${FUJI_COMMON}/src/fujimail.c
        ${FUJI_COMMON}/src/fuji_cfg.c
        ${FUJI_COMMON}/src/fuji_port.c
        ${FUJI_COMMON}/src/fuji_watchdog.c
    LIBRARIES hardware_pwm hardware_flash hardware_sync hardware_dma
    OPTIMIZE -O2
    CORE1 zx_core1_main zx_bus zx_ring zx_arena zx_ay_ring zx_sysrom zx_fujinet_rom _configrom
    CORE1_NO_CALLS
)
target_compile_definitions(${PROJECT_NAME} PRIVATE FUJIZX_HARLEQUIN=1)
else()
# Everything runs from SRAM: core1 can never take an XIP miss, and the flash
# is free for the image store. CORE1 is checked after the link.
fujicart_firmware(${PROJECT_NAME}
    USB_PRODUCT "FujiNet ZX Spectrum Card"
    SOURCES
        src/main.c
        src/zx_service.c
        src/zx_snflash.c
        src/zx_w5100.c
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
endif()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
fujicart_configrom(${PROJECT_NAME} ROM config-zxspectrum.bin CHECKS --blocks 4096 ${ZX_ROM_PLACE})
fujicart_rom(${PROJECT_NAME} ROM fujizx-zxspectrum.bin HEADER fujizxrom.h
    ARGS --name zx_fujinet_rom --pad 4096 ${ZX_ROM_PLACE})

# SpectraNet's firmware stays in flash: it is copied to RAM only in SpectraNet mode.
set(SN_GEN ${CMAKE_CURRENT_BINARY_DIR}/spectranet)
add_custom_command(OUTPUT ${SN_GEN}/fujispectranet.h
    COMMAND ${CMAKE_COMMAND} -E make_directory ${SN_GEN}
    COMMAND ${Python3_EXECUTABLE} ${FUJICART_MKROMH} --name zx_spectranet_rom --pad 4096
            --in-flash --from pico/roms/spectranet.bin -o ${SN_GEN}/fujispectranet.h
            ${FUJICART_ROMS}/spectranet.bin
    DEPENDS ${FUJICART_ROMS}/spectranet.bin ${FUJICART_MKROMH}
    COMMENT "fujispectranet.h from pico/roms/spectranet.bin"
    VERBATIM)
target_sources(${PROJECT_NAME} PRIVATE ${SN_GEN}/fujispectranet.h)
target_include_directories(${PROJECT_NAME} PRIVATE ${SN_GEN})

