#!/usr/bin/env bash
# build-cart.sh -- build the RP2040 cartridge firmware: [board], as
# pico/common/scripts/build-cart.lib.sh describes.
CART_BOARD=fujiarcadia
CART_ELF=fujiarcadia
CART_CONFIG=build/config.bin

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
