#!/usr/bin/env bash
# build-cart.sh -- build the RP2354B cartridge firmware: [board], as
# pico/common/scripts/build-cart.lib.sh describes.
CART_BOARD=fujisms_rp2354b
CART_ELF=fujisms
CART_CONFIG=build/config.sms

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
