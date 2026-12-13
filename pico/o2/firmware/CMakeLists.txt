cmake_minimum_required(VERSION 3.13)

# FUJINET: another board than PicoPAC's: -DPICO_BOARD=fujio2_rp2354b builds for
# the FujiNet-O2 Rev0 cart. Its boards/ file sets the platform, and the SDK
# resolves the board when it is imported, so both come first.
if(PICO_BOARD AND NOT PICO_BOARD STREQUAL "myboard")
    set(PICO_BOARD_HEADER_DIRS ${CMAKE_CURRENT_LIST_DIR}/boards)
    include(${CMAKE_CURRENT_LIST_DIR}/boards/${PICO_BOARD}.cmake)
    set(FUJI_O2_BOARD ${PICO_BOARD})
endif()

# initialize the SDK based on PICO_SDK_PATH
# note: this must happen before project()
include(${CMAKE_CURRENT_LIST_DIR}/../../common/cmake/pico_sdk_import.cmake)

project(PicoPAC_cart)

if(NOT FUJI_O2_BOARD)
set(PICO_BOARD_HEADER_DIRS ${CMAKE_SOURCE_DIR}) 
set(PICO_BOARD myboard)
endif()

# initialize the Raspberry Pi Pico SDK
pico_sdk_init()

# FujiBus, shared with the other carts. The USB device stays here: it adds MSC.
set(FUJI_COMMON ${CMAKE_CURRENT_LIST_DIR}/../../common)

add_executable(PicoPAC_cart)

# 16megs of flash on purple pico clones
if(PICO_BOARD STREQUAL "myboard")
target_compile_definitions(PicoPAC_cart PRIVATE
    PICO_FLASH_SIZE_BYTES=16777216
)
endif()

target_compile_options(PicoPAC_cart PRIVATE "-Os")

# FUJINET: on by default in this fork -- the FujiNet mailbox is the whole point
# of it. Build with -DCONFIG_FUJINET=OFF for a stock PicoPAC.
option(CONFIG_FUJINET "Enable the FujiNet mailbox" ON)
if(CONFIG_FUJINET)
    target_compile_definitions(PicoPAC_cart PRIVATE CONFIG_FUJINET=1)
    # On the RP2040 the bus loop needs 270 MHz, which wants the core voltage
    # raised; other boards name their clock in their header.
    if(PICO_BOARD STREQUAL "myboard")
        target_compile_definitions(PicoPAC_cart PRIVATE
            FUJI_SYS_CLOCK_KHZ=270000 FUJI_VREG_VOLTAGE=VREG_VOLTAGE_1_20)
    endif()
endif()

#pico_set_linker_script(PicoPAC_cart ${CMAKE_CURRENT_SOURCE_DIR}/memmap_custom.ld)

target_sources(PicoPAC_cart PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/main.c
    ${CMAKE_CURRENT_LIST_DIR}/picopac_cart.c
    ${CMAKE_CURRENT_LIST_DIR}/msc_disk.c
    ${CMAKE_CURRENT_LIST_DIR}/usb_descriptors.c
    ${CMAKE_CURRENT_LIST_DIR}/fatfs_disk.c
    ${CMAKE_CURRENT_LIST_DIR}/flash_fs.c
    ${CMAKE_CURRENT_LIST_DIR}/fatfs/ff.c
    ${CMAKE_CURRENT_LIST_DIR}/fatfs/ffunicode.c
    ${CMAKE_CURRENT_LIST_DIR}/fatfs/diskio.c
) 

# FUJINET additions. Deliberately kept in src/ and include/ rather than mixed
# in with the vendored files, so an upstream merge stays a readable diff.
if(CONFIG_FUJINET)
target_sources(PicoPAC_cart PUBLIC
    ${FUJI_COMMON}/src/fujibus.c
    ${FUJI_COMMON}/src/fujibus_usb.c
    ${CMAKE_CURRENT_LIST_DIR}/src/fuji_cart.c
    ${CMAKE_CURRENT_LIST_DIR}/src/fujimail.c
    ${CMAKE_CURRENT_LIST_DIR}/src/fujinet.c
    ${CMAKE_CURRENT_LIST_DIR}/src/fujiboot.c
    ${CMAKE_CURRENT_LIST_DIR}/src/o2map.c
)
endif()

target_include_directories(PicoPAC_cart PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/fatfs
    ${CMAKE_CURRENT_LIST_DIR}/include
    ${FUJI_COMMON}/include
)

# FUJINET: fujiconfigrom.h, made from pico/roms/ or build-cart.sh's fresh client
if(CONFIG_FUJINET)
    include(${FUJI_COMMON}/cmake/fujicart_configrom.cmake)
    fujicart_configrom(PicoPAC_cart ROM config-o2.bin CHECKS --blocks 1024)
endif()

# stdio_usb would print on the CDC port FujiBus owns, so only a stock build gets it.
if(CONFIG_FUJINET)
    pico_enable_stdio_usb(PicoPAC_cart 0)
else()
    pico_enable_stdio_usb(PicoPAC_cart 1)
endif()
pico_enable_stdio_uart(PicoPAC_cart 0)

# In addition to pico_stdlib required for common PicoSDK functionality, add dependency on tinyusb_device
# for TinyUSB device support
target_link_libraries(PicoPAC_cart PUBLIC pico_stdlib hardware_flash hardware_vreg tinyusb_device pico_multicore)
#target_link_libraries(PicoPAC_cart PUBLIC pico_stdlib hardware_flash)

# create map/bin/hex/uf2 file in addition to ELF.
pico_add_extra_outputs(PicoPAC_cart)


