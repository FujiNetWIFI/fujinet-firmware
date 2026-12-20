#!/usr/bin/env bash
# build-cart.sh -- build the template cartridge's firmware: [board], as
# pico/common/scripts/build-cart.lib.sh describes.
# Without FUJI_CONFIG_ROM it serves tools/standin.py's 8K of $FF carrying only the mailbox
# claim, which links and paints the mailbox but runs nothing.
CART_BOARD=fujitemplate_rp2354b
CART_ELF=fujitemplate

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
