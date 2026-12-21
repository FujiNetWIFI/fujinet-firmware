cmake_minimum_required(VERSION 3.13)

set(FUJI_DEFAULT_BOARD fujizx_rp2354b)
include(${CMAKE_CURRENT_LIST_DIR}/../../common/cmake/fujicart_pre.cmake)

project(fujizx C CXX ASM)

pico_sdk_init()

# The board's own pieces come from boards/${PICO_BOARD}.cmake: its directory (zx_board.h,
# zx_board_rp.h), sources, libraries, what core1 reaches (ZX_BOARD_CORE1) and where the code
# runs (ZX_BOARD_RAM: COPY_TO_RAM, or nothing for XIP). Core1 never takes an XIP miss either
# way; CORE1 is checked after the link.
fujicart_firmware(${PROJECT_NAME} ${ZX_BOARD_RAM}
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
        ${ZX_BOARD_SOURCES}
    LIBRARIES hardware_pwm hardware_flash hardware_sync ${ZX_BOARD_LIBRARIES}
    OPTIMIZE -O2
    CORE1 zx_core1_main zx_bus zx_ring zx_arena ${ZX_BOARD_CORE1}
    CORE1_NO_CALLS
)
target_include_directories(${PROJECT_NAME} PRIVATE ${ZX_BOARD_DIR})
find_package(Python3 REQUIRED COMPONENTS Interpreter)
fujicart_configrom(${PROJECT_NAME} ROM config-zxspectrum.bin CHECKS --blocks 4096
    ${ZX_BOARD_ROM_PLACE})
fujicart_rom(${PROJECT_NAME} ROM fujizx-zxspectrum.bin HEADER fujizxrom.h
    ARGS --name zx_fujinet_rom --pad 4096 ${ZX_BOARD_ROM_PLACE})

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

