# The bus side (window, traps, ports, snoops, the ZX Printer's framing) and core0's card
# service (fingerprint, the cartridge, card commands, printer bands, SpectraNet mode), with
# a fake platform; SpectraNet's flash and W5100 engines on their own. Each test builds against
# one board's pieces (boards/<board>/zx_board.h): the card's, or Harlequin-FN's for
# test_harlequin (Don Superfo's decode, the ROM set, the AY's ports) and test_ay (its AY).
TESTS = test_bus test_service test_flash test_w5100 test_harlequin test_ay
CARD = -I../boards/fujizx_rp2354b
HARLEQUIN = -I../boards/fujizx_harlequin
ZX_SERVICE_SRCS = $(SRC)/zx_service.c $(SRC)/zx_snflash.c $(SRC)/zx_w5100.c
test_bus_SRCS = $(ZX_SERVICE_SRCS)
test_bus_CFLAGS = $(CARD)
test_service_SRCS = $(ZX_SERVICE_SRCS)
test_service_CFLAGS = $(CARD)
test_flash_SRCS = $(SRC)/zx_snflash.c
test_flash_CFLAGS = $(CARD)
test_w5100_SRCS = $(SRC)/zx_w5100.c
test_w5100_CFLAGS = $(CARD)
test_harlequin_SRCS = $(ZX_SERVICE_SRCS)
test_harlequin_CFLAGS = $(HARLEQUIN)
test_harlequin_DEPS = $(wildcard ../boards/fujizx_harlequin/*.h)
test_ay_SRCS = ../boards/fujizx_harlequin/zx_ay.c
test_ay_CFLAGS = $(HARLEQUIN)

include ../../../common/host_test/cart.mk
