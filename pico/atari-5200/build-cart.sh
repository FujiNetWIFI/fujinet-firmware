#!/usr/bin/env bash
# build-cart.sh -- build the RP2354B cartridge firmware: [board], as
# pico/common/scripts/build-cart.lib.sh describes.
CART_BOARD=fuji5200_rp2354b
CART_ELF=fuji5200
CART_CONFIG=build/config.bin

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
