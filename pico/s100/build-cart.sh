#!/usr/bin/env bash
# build-cart.sh -- build the RP2354B S-100 card firmware: [--baked] [board], as
# pico/common/scripts/build-cart.lib.sh describes.
#
# The boot page and the loader come from pico/roms/. CONFIG, image 0, is $FUJI_CONFIG (the
# fujinet-config s100-rom build), else the BOOTCHECK stand-in build.sh makes.
CART_BOARD=fujis100_rp2354b
CART_ELF=fujis100

cart_gen() {
    CONFIG_ROM=${FUJI_CONFIG:-build/client/bootcheck.bin}
    echo "build-cart.sh: baking $CONFIG_ROM"
}

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
