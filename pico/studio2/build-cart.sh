#!/usr/bin/env bash
# build-cart.sh -- build the RP2354B cartridge firmware: [board], as
# pico/common/scripts/build-cart.lib.sh describes.
CART_BOARD=fujistudio2_rp2354b
CART_ELF=fujistudio2
CART_CONFIG=build/config.st2

# A .st2 the cart could not serve is refused here, not at the console.
cart_check() {
    python3 tools/checkcfg.py "$1"
}

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
