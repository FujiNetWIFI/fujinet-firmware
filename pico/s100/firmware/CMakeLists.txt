cmake_minimum_required(VERSION 3.13)

set(FUJI_DEFAULT_BOARD fujis100_rp2354b)
include(${CMAKE_CURRENT_LIST_DIR}/../../common/cmake/fujicart_pre.cmake)

project(fujis100 C CXX ASM)

pico_sdk_init()

# Everything runs from SRAM, so core1 never waits on a flash cache miss.
fujicart_firmware(${PROJECT_NAME}
    USB_PRODUCT "FujiNet S-100"
    SOURCES
        src/main.c
        src/s100_regs.c
        src/s100_fdc.c
        src/s100_2sio.c
        src/s100_link.c
        ${FUJI_COMMON}/usb/usb_descriptors.c
        ${FUJI_COMMON}/src/fujibus.c
        ${FUJI_COMMON}/src/fuji_iolink.c
        ${FUJI_COMMON}/src/fuji_tcache.c
    LIBRARIES hardware_pio
    PIO src/s100_bus.pio
    COPY_TO_RAM
    OPTIMIZE -O2
    CORE1 s100_core1_main card
)
fujicart_configrom(${PROJECT_NAME} ROM config-s100.bin)

# the boot page with its patch sites, and the loader
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(S100_ROMS ${CMAKE_CURRENT_BINARY_DIR}/roms)
set(S100_ROM_FILES ${FUJICART_ROMS}/bootpage-s100.bin ${FUJICART_ROMS}/bootpage-s100.sites
    ${FUJICART_ROMS}/loader-s100.bin)
set(S100_MKPAGEH ${CMAKE_CURRENT_LIST_DIR}/../tools/mkpageh.py)
add_custom_command(OUTPUT ${S100_ROMS}/s100_bootpage.h ${S100_ROMS}/s100_images.h
    COMMAND ${Python3_EXECUTABLE} ${S100_MKPAGEH} ${S100_ROMS} ${S100_ROM_FILES}
    DEPENDS ${S100_ROM_FILES} ${S100_MKPAGEH}
    COMMENT "s100_bootpage.h and s100_images.h from pico/roms/"
    VERBATIM)
target_sources(${PROJECT_NAME} PRIVATE ${S100_ROMS}/s100_bootpage.h ${S100_ROMS}/s100_images.h)
target_include_directories(${PROJECT_NAME} BEFORE PRIVATE ${S100_ROMS})
