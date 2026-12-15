# The bus side (window, traps, ports, snoops, the ZX Printer's framing) and core0's card
# service (fingerprint, the cartridge, card commands, printer bands, SpectraNet mode), with
# a fake platform; SpectraNet's flash and W5100 engines on their own.
TESTS = test_bus test_service test_flash test_w5100
ZX_SERVICE_SRCS = $(SRC)/zx_service.c $(SRC)/zx_snflash.c $(SRC)/zx_w5100.c
test_bus_SRCS = $(ZX_SERVICE_SRCS)
test_service_SRCS = $(ZX_SERVICE_SRCS)
test_flash_SRCS = $(SRC)/zx_snflash.c
test_w5100_SRCS = $(SRC)/zx_w5100.c

include ../../../common/host_test/cart.mk
