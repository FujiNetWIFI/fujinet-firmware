#!/usr/bin/env bash
# build-cart.sh -- build the template cartridge's firmware: [--baked] [board], as
# pico/common/scripts/build-cart.lib.sh describes.
#
# Client: $FUJI_CLIENT if set; else tools/standin.py's 8K of $FF carrying only the mailbox
# claim, which links and paints the mailbox but runs nothing. A real cart serves its CONFIG
# from pico/roms/.
CART_BOARD=fujitemplate_rp2354b
CART_ELF=fujitemplate

cart_gen() {
    CONFIG_ROM=${FUJI_CLIENT:-}
    [ -z "$CONFIG_ROM" ] || echo "build-cart.sh: baking $CONFIG_ROM"
}

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
