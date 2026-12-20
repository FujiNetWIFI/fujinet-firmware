#!/usr/bin/env bash
# build-cart.sh -- build the Atari 2600 cartridge firmware: [board], as
# pico/common/scripts/build-cart.lib.sh describes.
CART_BOARD=fujivcs_rp2354a
CART_ELF=fujivcs
CART_CONFIG=build/config.bin

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
