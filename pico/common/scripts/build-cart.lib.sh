# build-cart.lib.sh -- the part of every cart's build-cart.sh that is the same. A cart sets
# CART_BOARD (the default board), CART_ELF (the firmware's name), and CART_CONFIG where
# fujinet-config's `make install` leaves its CONFIG, if it does; cart_check, if defined, vets a
# client before it is served. Then it sources this:
#
#   ./build-cart.sh [board]
#
# The firmware serves $FUJI_CONFIG_ROM if set (any client image, such as a bring-up client from
# fujinet-dbc-clients), else CART_CONFIG if it is there, else the CONFIG in pico/roms/.

set -euo pipefail
cd "$(dirname "$0")"

BOARD=${1:-$CART_BOARD}
OUT=build/fw-$BOARD
CONFIG_ROM=${FUJI_CONFIG_ROM:-}
if [ -z "$CONFIG_ROM" ] && [ -n "${CART_CONFIG:-}" ] && [ -f "$CART_CONFIG" ]; then
    CONFIG_ROM=$CART_CONFIG
fi
if [ -n "$CONFIG_ROM" ]; then
    CONFIG_ROM=$(realpath "$CONFIG_ROM")
    if declare -F cart_check >/dev/null; then cart_check "$CONFIG_ROM"; fi
    echo "build-cart.sh: baking $CONFIG_ROM"
fi

# FUJI_CONFIG_ROM is always passed, so an empty one clears what an earlier run cached; a
# FUJI_GEN that does not exist keeps an old build/gen out.
export PICO_SDK_PATH="${PICO_SDK_PATH:-/usr/share/pico-sdk}"
cmake -S firmware -B "$OUT" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DPICO_BOARD="$BOARD" -DFUJI_GEN="$PWD/build/none" \
    -DFUJI_CONFIG_ROM="$CONFIG_ROM"
ninja -C "$OUT"

echo "build-cart.sh: $OUT/$CART_ELF.uf2"
