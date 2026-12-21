# The bus side (window, traps, ports, snoops, the ZX Printer's framing) and core0's card
# service (fingerprint, the cartridge, card commands, printer bands, SpectraNet mode), with
# a fake platform; SpectraNet's flash and W5100 engines on their own. test_harlequin builds
# the same for Harlequin-FN (FUJIZX_HARLEQUIN): Don Superfo's decode, the ROM set, the AY's
# ports; test_ay is the AY it plays.
TESTS = test_bus test_service test_flash test_w5100 test_harlequin test_ay
ZX_SERVICE_SRCS = $(SRC)/zx_service.c $(SRC)/zx_snflash.c $(SRC)/zx_w5100.c
test_bus_SRCS = $(ZX_SERVICE_SRCS)
test_service_SRCS = $(ZX_SERVICE_SRCS)
test_flash_SRCS = $(SRC)/zx_snflash.c
test_w5100_SRCS = $(SRC)/zx_w5100.c
test_harlequin_SRCS = $(ZX_SERVICE_SRCS)
test_harlequin_CFLAGS = -DFUJIZX_HARLEQUIN=1
test_ay_SRCS = $(SRC)/zx_ay.c

include ../../../common/host_test/cart.mk
