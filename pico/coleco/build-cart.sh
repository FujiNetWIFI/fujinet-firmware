#!/usr/bin/env bash
# build-cart.sh -- build the cartridge firmware: [board], as
# pico/common/scripts/build-cart.lib.sh describes.
CART_BOARD=fujicoleco
CART_ELF=fujicoleco
CART_CONFIG=build/config.bin

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
