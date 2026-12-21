#!/usr/bin/env bash
# apply.sh /path/to/mame -- graft the card into a MAME tree, idempotently: the device model
# and the firmware's own sources into src/devices/bus/spectrum/ and bus.lua, and a "fujinet"
# option in the 48K, 128K and +3 expansion slots. Then, in that tree:
#   make SUBTARGET=zx REGENIE=1 NOWERROR=1 \
#        SOURCES=src/mame/sinclair/spectrum.cpp,src/mame/sinclair/spec128.cpp,src/mame/sinclair/specpls3.cpp

set -euo pipefail
cd "$(dirname "$0")"

MAME=${1:?usage: apply.sh /path/to/mame}
BUSDIR="$MAME/src/devices/bus/spectrum"
EXP="$BUSDIR/exp.cpp"
FIRMWARE=../firmware
ROMS=../build/fw-fujizx_rp2354b/roms
CONFIG_H=../build/fw-fujizx_rp2354b/configrom/fujiconfigrom.h
SPECTRANET_H=../build/fw-fujizx_rp2354b/spectranet/fujispectranet.h

[ -d "$BUSDIR" ] || { echo "apply.sh: $BUSDIR missing" >&2; exit 1; }
for header in "$CONFIG_H" "$SPECTRANET_H" "$ROMS/fujizxrom.h"; do
    if [ ! -f "$header" ]; then
        echo "apply.sh: $header missing; run ../build-cart.sh" >&2
        exit 1
    fi
done

. ../../common/emu/graft.lib.sh

graft "$BUSDIR" fujinet.cpp fujinet.h
graft_common "$BUSDIR" fujitcp fujimail fujibus fuji_mailbox_proto fuji_mailbox_check
graft "$BUSDIR" "$FIRMWARE"/src/{zx_service,zx_snflash,zx_w5100}.c \
    "$FIRMWARE"/include/{fuji_mailbox,fuji_store_cfg,zx_card,zx_inline,zx_service}.h \
    "$FIRMWARE"/include/{zx_snflash,zx_w5100}.h "$FIRMWARE"/boards/fujizx_rp2354b/zx_board.h \
    "$CONFIG_H" "$SPECTRANET_H" "$ROMS/fujizxrom.h"
graft_fujins "$BUSDIR" zx zx_service.cpp zx_snflash.cpp zx_w5100.cpp
graft_lua spectrum kempjoy.h

if ! grep -q "SPECTRUM_FUJINET" "$EXP"; then
    python3 - "$EXP" <<'EOF2'
import sys
path = sys.argv[1]
text = open(path).read()
inc = '#include "kempjoy.h"\n'
if inc not in text:
    sys.exit("apply.sh: exp.cpp include anchor not found")
text = text.replace(inc, inc + '#include "fujinet.h"\n', 1)
opt = '\tdevice.option_add("kempjoy", SPECTRUM_KEMPJOY);\n'
count = text.count(opt)
if count != 3:
    sys.exit("apply.sh: exp.cpp has %d kempjoy options, expected 3" % count)
text = text.replace(opt, '\tdevice.option_add("fujinet", SPECTRUM_FUJINET);\n' + opt)
open(path, "w").write(text)
EOF2
    echo "apply.sh: exp.cpp updated"
fi

echo "apply.sh: done"
