#!/usr/bin/env bash
# build-cart.sh -- build the RP2354B card firmware: [--baked | --bake] [board], as
# pico/common/scripts/build-cart.lib.sh describes.
#
# CONFIG: $FUJI_CONFIG if set, else build/config.bin (fujinet-config's zxspectrum CONFIG),
# else pico/roms/config-zxspectrum.bin; its font goes to build/gen/config-font.bin for run.sh.
# The ROM is build/rom/fujizx.bin.
CART_BOARD=fujizx_rp2354b
CART_ELF=fujizx
CART_BAKE="fujizxrom.h"

cart_gen() {
    if [ ! -f build/rom/fujizx.bin ]; then
        echo "build-cart.sh: build/rom/fujizx.bin missing; run ./build.sh first" >&2
        exit 1
    fi
    python3 -I ../common/tools/mkromh.py --name zx_fujinet_rom --pad 4096 \
        --from pico/zxspectrum/rom/ -o build/gen/fujizxrom.h build/rom/fujizx.bin
    if [ -n "${FUJI_CONFIG:-}" ]; then
        CONFIG_ROM=$FUJI_CONFIG
    elif [ -f build/config.bin ]; then
        CONFIG_ROM=build/config.bin
    fi
    echo "build-cart.sh: CONFIG ${CONFIG_ROM:-pico/roms/config-zxspectrum.bin}"
    # its font, for run.sh's screen reader
    python3 -I tools/cfgfont.py "${CONFIG_ROM:-../roms/config-zxspectrum.bin}" build/gen/config-font.bin
}

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
