#!/usr/bin/env bash
# build-cart.sh -- build the RP2354B cartridge firmware.
#
# Usage: ./build-cart.sh [board]          default board: fujines_rp2354b
#
# Regenerates nesloaderrom.h into build/gen, then builds with the pico-sdk, which makes
# fujiconfigrom.h from the client.
# Baked client: $FUJI_CLIENT, else build/config.nes (fujinet-config/nes), else
# the bring-up stand-ins fujicfg, fujitest, hello.
set -euo pipefail
cd "$(dirname "$0")"

BOARD=${1:-fujines_rp2354b}
if [ -n "${FUJI_CLIENT:-}" ]; then
    CLIENT=$FUJI_CLIENT
elif [ -f build/config.nes ]; then
    CLIENT=config
else
    CLIENT=fujicfg
fi
if [ ! -f "build/$CLIENT.nes" ] && [ "$CLIENT" = fujicfg ]; then
    for fallback in fujitest hello; do
        if [ -f "build/$fallback.nes" ]; then
            echo "build-cart.sh: no fujicfg.nes yet; baking $fallback instead" >&2
            CLIENT=$fallback
            break
        fi
    done
fi
[ -f "build/$CLIENT.nes" ] || { echo "build-cart.sh: build/$CLIENT.nes missing; run ./build.sh first" >&2; exit 1; }
[ -f build/loader.bin ] || { echo "build-cart.sh: build/loader.bin missing; run ./build.sh loader" >&2; exit 1; }

echo "build-cart.sh: baking build/$CLIENT.nes"
mkdir -p build/gen
python3 tools/mkloaderh.py build/loader.bin > build/gen/nesloaderrom.h
grep -q "^static const unsigned char" build/gen/nesloaderrom.h \
    || { echo "build-cart.sh: build/gen/nesloaderrom.h was not generated" >&2; exit 1; }

export PICO_SDK_PATH="${PICO_SDK_PATH:-/usr/share/pico-sdk}"
cmake -S firmware -B "firmware/build-$BOARD" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DPICO_BOARD="$BOARD" \
    -DFUJI_CONFIG_ROM="$PWD/build/$CLIENT.nes"
ninja -C "firmware/build-$BOARD"
python3 tools/checksram.py "firmware/build-$BOARD/fujines.elf"
echo "build-cart.sh: firmware/build-$BOARD/fujines.uf2"
