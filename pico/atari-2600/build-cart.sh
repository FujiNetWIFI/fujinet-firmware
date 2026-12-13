#!/usr/bin/env bash
# build-cart.sh -- build the Atari 2600 cartridge firmware: [--baked | --bake] [board], as
# pico/common/scripts/build-cart.lib.sh describes.
#
# Client: $FUJI_CLIENT if set; else build/config.bin (CONFIG from fujinet-config/atari-2600);
# else the fujidir stand-in, which ./build.sh makes.
CART_BOARD=fujivcs_rp2354a
CART_ELF=fujivcs
CART_BAKE="vcsarbios.h"

cart_gen() {
    local client=${FUJI_CLIENT:-}

    if [ -z "$client" ]; then
        client=build/config.bin
        [ -f "$client" ] || client=build/fujidir.bin
    fi
    [ -f "$client" ] || { echo "build-cart.sh: $client missing; run ./build.sh first" >&2; exit 1; }
    # The Supercharger BIOS ./build.sh arbios assembles, else the one already baked.
    [ -f build/gen/vcsarbios.h ] || cp firmware/baked/vcsarbios.h build/gen/
    echo "build-cart.sh: baking $client"
    CONFIG_ROM=$client
}

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
