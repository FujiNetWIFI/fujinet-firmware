#!/usr/bin/env bash
# build-cart.sh -- build the RP2354B card firmware: [board], as
# pico/common/scripts/build-cart.lib.sh describes.
CART_BOARD=fujizx_rp2354b
CART_ELF=fujizx
CART_CONFIG=build/config.bin

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
