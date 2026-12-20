#!/usr/bin/env bash
# build-cart.sh -- build the RP2040 Videocart firmware: [board], as
# pico/common/scripts/build-cart.lib.sh describes.
CART_BOARD=fujichannelf
CART_ELF=fujichannelf
CART_CONFIG=build/config.bin

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
