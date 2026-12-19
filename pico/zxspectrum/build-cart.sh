#!/usr/bin/env bash
# build-cart.sh -- build the RP2354B card firmware: [--baked] [board], as
# pico/common/scripts/build-cart.lib.sh describes.
#
# CONFIG: $FUJI_CONFIG if set, else build/config.bin (fujinet-config's zxspectrum CONFIG),
# else pico/roms/config-zxspectrum.bin. The FujiNet ROM comes from pico/roms/.
CART_BOARD=fujizx_rp2354b
CART_ELF=fujizx

cart_gen() {
    if [ -n "${FUJI_CONFIG:-}" ]; then
        CONFIG_ROM=$FUJI_CONFIG
    elif [ -f build/config.bin ]; then
        CONFIG_ROM=build/config.bin
    fi
    echo "build-cart.sh: CONFIG ${CONFIG_ROM:-pico/roms/config-zxspectrum.bin}"
}

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
