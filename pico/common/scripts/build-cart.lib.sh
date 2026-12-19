# build-cart.lib.sh -- the part of every cart's build-cart.sh that is the same. A cart sets
# CART_BOARD (the default board), CART_ELF (the firmware's name) and cart_gen (sets CONFIG_ROM
# to the client to serve, writes any other headers into build/gen), then sources this:
#
#   ./build-cart.sh [board]           cart_gen, then build
#   ./build-cart.sh --baked [board]   build from the ROMs in pico/roms/ alone, with none of the
#                                     console's tools (CI, the ESP32 build)

set -euo pipefail
cd "$(dirname "$0")"

MODE=gen
case "${1:-}" in
    --baked) MODE=baked; shift ;;
esac
BOARD=${1:-$CART_BOARD}
GEN=$PWD/build/gen
OUT=build/fw-$BOARD
CONFIG_ROM=

if [ "$MODE" = baked ]; then
    GEN=$PWD/build/none
else
    mkdir -p build/gen
    cart_gen
    [ -z "$CONFIG_ROM" ] || CONFIG_ROM=$(realpath "$CONFIG_ROM")
fi

# FUJI_CONFIG_ROM is always passed, so an empty one clears what an earlier run cached.
export PICO_SDK_PATH="${PICO_SDK_PATH:-/usr/share/pico-sdk}"
cmake -S firmware -B "$OUT" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DPICO_BOARD="$BOARD" -DFUJI_GEN="$GEN" \
    -DFUJI_CONFIG_ROM="$CONFIG_ROM"
ninja -C "$OUT"

echo "build-cart.sh: $OUT/$CART_ELF.uf2"
