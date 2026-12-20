#!/usr/bin/env bash
# build-cart.sh -- build the RP2354B S-100 card firmware: [board], as
# pico/common/scripts/build-cart.lib.sh describes.
CART_BOARD=fujis100_rp2354b
CART_ELF=fujis100

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
