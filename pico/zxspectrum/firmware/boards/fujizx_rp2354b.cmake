# fujizx_rp2354b: the FujiNet ZX Spectrum card -- an RP2354B (RP2350B die + 2 MB flash
# in the package, QFN-80) on the Spectrum edge through LVC buffers. Pin map in
# include/zx_card.h.
set(PICO_PLATFORM rp2350)
set(PICO_FLASH_SIZE_BYTES 2097152)
# The card's own pieces of the firmware: boards/fujizx_rp2354b/ (its ROM2OE and debug-UART
# pins; every hook does nothing). Everything runs from SRAM, so the flash is free for the image
# store.
set(ZX_BOARD_DIR ${CMAKE_CURRENT_LIST_DIR}/fujizx_rp2354b)
set(ZX_BOARD_SOURCES)
set(ZX_BOARD_LIBRARIES)
set(ZX_BOARD_CORE1)
set(ZX_BOARD_RAM COPY_TO_RAM)
set(ZX_BOARD_ROM_PLACE)
