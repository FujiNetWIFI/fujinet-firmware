# The bus side (window, traps, ports, snoops, the ZX Printer's framing) and core0's card
# service (fingerprint, the cartridge, card commands, printer bands), with a fake platform.
TESTS = test_bus test_service
test_bus_SRCS = $(SRC)/zx_service.c
test_service_SRCS = $(SRC)/zx_service.c

include ../../../common/host_test/cart.mk
