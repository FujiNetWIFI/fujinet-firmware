#!/usr/bin/env bash
# build-cart.sh -- build the RP2354B cartridge firmware: [--baked] [board], as
# pico/common/scripts/build-cart.lib.sh describes.
#
# Client: $FUJI_CLIENT if set; else build/config.sms (the real CONFIG from
# fujinet-config/sms); else fujitest; else hello. The loader comes from pico/roms/.
CART_BOARD=fujisms_rp2354b
CART_ELF=fujisms

cart_gen() {
    if [ -n "${FUJI_CLIENT:-}" ]; then
        CLIENT=$FUJI_CLIENT
    elif [ -f build/config.sms ]; then
        CLIENT=config
    else
        CLIENT=fujitest
        [ -f build/fujitest.sms ] || CLIENT=hello
    fi
    [ -f "build/$CLIENT.sms" ] || { echo "build-cart.sh: build/$CLIENT.sms missing; run ./build.sh first" >&2; exit 1; }
    echo "build-cart.sh: baking build/$CLIENT.sms"
    CONFIG_ROM=build/$CLIENT.sms
}

. "$(dirname "$0")/../common/scripts/build-cart.lib.sh"
