# What emulation cannot check: MAME hands the cart a clean byte on a write, so test_busio
# covers the data_prev sampling, and the glyph compositor never runs there at all.
# test_fujimail is pico/common's, against this cart's fuji_mailbox.h.
TOOLS = ../../tools
GEN = $(OUT)/gen

TESTS = test_render test_busio test_vcsmap test_dpc test_ar test_fujimail test_pathjob test_swap test_fuji_cart test_k36
test_render_SRCS = $(SRC)/vcs_render.c
test_render_DEPS = $(GEN)/vcs_font.h $(GEN)/render_gold.h
test_fujimail_SRCS = $(COMMON)/src/fujimail.c
# K36_ROM=<his Solid Color Rows.bin> also holds the kernel lines to his ROM.
test_k36_SRCS = $(SRC)/vcs_k36.c
# The path ops as core1 runs them, a step at a time.
test_pathjob_CFLAGS = -DVCS_CART_DEFER_PATH
# The swap as the cart runs it, on pico/common's SDK stubs; no emulator graft builds fuji_cart.c.
test_fuji_cart_SRCS = $(SRC)/fuji_cart.c $(SRC)/vcs_render.c $(SRC)/vcs_k36.c $(COMMON)/src/fujimail.c
test_fuji_cart_CFLAGS = -I$(COMMON)/host_test/stub
test_fuji_cart_DEPS = $(GEN)/vcs_font.h
C_ONLY_SRCS = $(SRC)/fuji_cart.c
EXTRA_CFLAGS = -I$(GEN)
$(foreach test,$(TESTS),$(eval $(test)_DEPS += $$(GEN)/vcsarbios.h))

include ../../../common/host_test/cart.mk

# Both generated from tools/vcsfont.py, so the C and the reference cannot drift apart.
$(GEN)/vcs_font.h: $(TOOLS)/vcsfont.py $(TOOLS)/mkfont.py
	mkdir -p $(GEN)
	python3 $(TOOLS)/mkfont.py > $@

$(GEN)/render_gold.h: $(TOOLS)/vcsfont.py $(TOOLS)/mkrendergold.py
	mkdir -p $(GEN)
	python3 $(TOOLS)/mkrendergold.py > $@

# The Supercharger BIOS, made from pico/roms/ as the cart's build makes it.
$(GEN)/vcsarbios.h: $(COMMON)/../roms/arbios-atari-2600.bin $(COMMON)/tools/mkromh.py
	python3 $(COMMON)/tools/mkromh.py --name vcsar_bios --size 2048 -o $@ $<
