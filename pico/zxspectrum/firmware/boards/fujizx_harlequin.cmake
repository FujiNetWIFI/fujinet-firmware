# fujizx_harlequin: Harlequin-FN, Don Superfo's Harlequin 128 with the FujiNet ZX card's
# circuit on the board -- the card's RP2354B (RP2350B die + 2 MB flash in the package, QFN-80)
# on the Z80 bus through LVC buffers, serving the ROM and playing the AY. Pin map in
# include/zx_card.h.
set(PICO_PLATFORM rp2350)
set(PICO_FLASH_SIZE_BYTES 2097152)
