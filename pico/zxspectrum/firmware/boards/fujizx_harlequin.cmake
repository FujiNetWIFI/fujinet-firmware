# fujizx_harlequin: Harlequin-FN, Don Superfo's Harlequin 128 with the FujiNet ZX card's
# circuit on the board -- the card's RP2354B (RP2350B die + 2 MB flash in the package, QFN-80)
# on the Z80 bus through LVC buffers, serving the ROM and playing the AY.
set(PICO_PLATFORM rp2350)
set(PICO_FLASH_SIZE_BYTES 2097152)
# The board's own pieces: boards/fujizx_harlequin/ (the ROM set, the /ROMCS sense, the AY's
# ports and the AY). The 64K ROM set fills the SRAM core0's code used, so core0 runs from
# flash; core1, the state it reaches and every page it serves stay in SRAM (the ROMs --in-ram).
set(ZX_BOARD_DIR ${CMAKE_CURRENT_LIST_DIR}/fujizx_harlequin)
set(ZX_BOARD_SOURCES ${ZX_BOARD_DIR}/zx_harlequin.c ${ZX_BOARD_DIR}/zx_ay.c)
set(ZX_BOARD_LIBRARIES hardware_dma)
set(ZX_BOARD_CORE1 zx_hq zx_ay_ring zx_sysrom zx_fujinet_rom _configrom)
set(ZX_BOARD_RAM)
set(ZX_BOARD_ROM_PLACE --in-ram)
