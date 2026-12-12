#!/bin/bash
# Build the cartridge firmware.
#
#   ./build-cart.sh                         FujiNet build for PicoPAC's RP2040 (default)
#   ./build-cart.sh --stock                 stock PicoPAC, no mailbox
#   ./build-cart.sh --board fujio2_rp2354b  FujiNet build for the FujiNet-O2 Rev0 cart
#
# The console client the cartridge serves at power-up, first found of:
#   $FUJI_CLIENT                 a path to a cart image
#   build/config.bin             the real CONFIG, as `make install` in fujinet-config/o2 leaves it
#   $FUJINET_CONFIG/o2/build/config.bin    (default ~/Workspace/fujinet-config)
#   pico/roms/config-o2.bin                the committed one, when none of those exists
# A legacy 3K image or a protocol 2 (APPBANK) one; an APPBANK client is copied to RAM
# at boot, so keep it within 1K + 15 x 2K on the RP2040.
#
# Needs PICO_SDK_PATH, or a pico-sdk that cmake can find.
set -e
HERE="$(cd "$(dirname "$0")" && pwd)"
FUJI=ON
BOARD=
OUT="$HERE/firmware/build"
while [ $# -gt 0 ]; do
  case "$1" in
    --stock) FUJI=OFF; OUT="$HERE/firmware/build-stock" ;;
    --board) BOARD="$2"; OUT="$HERE/firmware/build-$2"; shift ;;
    *) echo "usage: $0 [--stock] [--board NAME]" >&2; exit 1 ;;
  esac
  shift
done

if [ "$FUJI" = ON ]; then
  CLIENT="${FUJI_CLIENT:-}"
  for cand in "$HERE/build/config.bin" \
              "${FUJINET_CONFIG:-$HOME/Workspace/fujinet-config}/o2/build/config.bin"; do
    [ -z "$CLIENT" ] && [ -f "$cand" ] && CLIENT="$cand"
  done
  if [ -n "$CLIENT" ]; then
    [ -f "$CLIENT" ] || { echo "build-cart.sh: $CLIENT missing" >&2; exit 1; }
    echo "build-cart.sh: baking $CLIENT"
    # Refuse an image the cartridge could not map or that does not start with a JMP.
    make -C "$HERE/firmware/host_test" >/dev/null
    CHECK="$("$HERE/build/host_test/test_o2map" "$CLIENT")" || {
      echo "$CHECK" | tail -3 >&2
      exit 1
    }
    echo "$CHECK" | tail -3 | head -1
    CLIENT="$(realpath "$CLIENT")"
  else
    echo "build-cart.sh: no CONFIG found; baking pico/roms/config-o2.bin"
  fi
fi

cmake -B "$OUT" -S "$HERE/firmware" -DCMAKE_BUILD_TYPE=Release \
      -DCONFIG_FUJINET=$FUJI ${BOARD:+-DPICO_BOARD=$BOARD} -G Ninja \
      -DFUJI_CONFIG_ROM="${CLIENT:-}"
ninja -C "$OUT"
arm-none-eabi-size "$OUT/PicoPAC_cart.elf"
echo "flash $OUT/PicoPAC_cart.uf2 in BOOTSEL mode"
