#!/usr/bin/env bash
# build-cart.sh -- build the RP2354B cartridge firmware.
#
# Usage: ./build-cart.sh [board]          default board: fujines_rp2354b
#
# Builds with the pico-sdk, which makes fujiconfigrom.h from the client and nesloaderrom.h from
# pico/roms/loader-nes.bin.
# The client served at power-on: $FUJI_CONFIG_ROM, else build/config.nes from
# fujinet-config's nes/ `make install`. There is no NES CONFIG in pico/roms/ yet.
set -euo pipefail
cd "$(dirname "$0")"

BOARD=${1:-fujines_rp2354b}
CLIENT=${FUJI_CONFIG_ROM:-}
if [ -z "$CLIENT" ] && [ -f build/config.nes ]; then
    CLIENT=build/config.nes
fi
if [ -z "$CLIENT" ]; then
    echo "build-cart.sh: set FUJI_CONFIG_ROM to a client, such as fujinet-dbc-clients'" \
         "nes/build/fujitest.nes" >&2
    exit 1
fi
echo "build-cart.sh: baking $CLIENT"

export PICO_SDK_PATH="${PICO_SDK_PATH:-/usr/share/pico-sdk}"
cmake -S firmware -B "firmware/build-$BOARD" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DPICO_BOARD="$BOARD" \
    -DFUJI_CONFIG_ROM="$(realpath "$CLIENT")"
ninja -C "firmware/build-$BOARD"
python3 tools/checksram.py "firmware/build-$BOARD/fujines.elf"
echo "build-cart.sh: firmware/build-$BOARD/fujines.uf2"
