#!/usr/bin/env bash
# run.sh -- a scenario on a MAME Spectrum with the card, against a fujinet-pc of its own.
#
#   ./run.sh <scenario> [--model DRIVER] [--async] [--show] [--keep]
#   ./run.sh all [--model DRIVER] [--async]     every scenario in emu/scenarios
#
# README.md lists the scenario header keys and the environment. Each run starts from
# emu/fnconfig.ini and an empty SD in build/run/fnpc, so nothing outside build/ changes.
set -euo pipefail
{ # parsed whole before it runs, so editing this file can't upset a run in progress
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../common/scripts/clients.lib.sh" zxspectrum
[ -d "$CLIENTS/build/client" ] || "$CLIENTS/build.sh" >&2
FNPC=${FNPC:-$HOME/Workspace/fnpc-zx}
export FUJINET_TCP=${FUJINET_TCP:-127.0.0.1:1950}
FNPC_WEB=${FNPC_WEB:-127.0.0.1:8070}
MAME=${MAME:-$HOME/Workspace/mame-zx}
ROMS=${ROMS:-$HOME/Workspace/mame/roms}
HTTP_PORT=8071                      # fntest.asm's URL
ECHO_PORT=8072                      # the stream scenarios' %open
TNFS_PORT=16384                     # SpectraNet's, which it can't change
OUT=$HERE/build/run
RUN=$OUT/fnpc
mkdir -p "$OUT"

SCENARIO=${1:?usage: run.sh <scenario|all> [--model DRIVER] [--async] [--show] [--keep]}
ARGV=("$@")
shift
MODEL_ARG= SHOW= KEEP= ASYNC=
while [ $# -gt 0 ]; do
    case $1 in
    --model) MODEL_ARG=$2; shift ;;
    --show) SHOW=1 ;;
    --async) ASYNC=1 ;;
    --keep) KEEP=1 ;;
    *) echo "run.sh: unknown option $1" >&2; exit 2 ;;
    esac
    shift
done

if [ "$SCENARIO" = all ]; then
    status=0
    for steps in "$HERE"/emu/scenarios/*.steps; do
        name=$(basename "$steps" .steps)
        if "$0" "$name" ${MODEL_ARG:+--model "$MODEL_ARG"} ${ASYNC:+--async} \
                > "$OUT/$name.out" 2>&1; then
            echo "PASS $name"
        else
            echo "FAIL $name (build/run/$name.out)"
            status=1
        fi
    done
    exit $status
fi

STEPS=$HERE/emu/scenarios/$SCENARIO.steps
[ -f "$STEPS" ] || { echo "run.sh: no $STEPS" >&2; exit 2; }
MODEL=spectrum RAM= TIMEOUT=120 MOUNTS=() HTTP= ECHO= PRINTER= PRINTOUT= SNAPCHECK= SD_FILES=
SETTINGS= TNFS= CLIENT=
while read -r semi key rest; do
    [ "$semi" = ";" ] || continue
    case $key in
    mount) MOUNTS+=("$rest") ;;
    sd) SD_FILES="$SD_FILES $rest" ;;
    model) MODEL=$rest ;;
    ram) RAM=$rest ;;
    timeout) TIMEOUT=$rest ;;
    http) HTTP=1 ;;
    echo) ECHO=1 ;;
    printer) PRINTER=$rest ;;
    printout) PRINTOUT=$rest ;;
    snapcheck) SNAPCHECK=$rest ;;
    settings) SETTINGS=$rest ;;
    tnfs) TNFS=$rest ;;
    client) CLIENT=$rest ;;
    async) ASYNC=1 ;;
    esac
done < "$STEPS"
# A TNFS server or a client on fixed ports: a network of the run's own.
if [ -n "$TNFS$CLIENT" ] && [ -z "${RUN_NETNS:-}" ]; then
    exec env RUN_NETNS=1 unshare -rn bash -c 'ip link set lo up && exec "$0" "$@"' \
        "$0" "${ARGV[@]}"
fi
[ -z "$MODEL_ARG" ] || MODEL=$MODEL_ARG

# A fresh SD and config.
rm -rf "$RUN"
mkdir -p "$RUN/SD/zx/run"
sed -e "s/@HOST@/${FUJINET_TCP%:*}/" -e "s/@PORT@/${FUJINET_TCP##*:}/" \
    "$HERE/emu/fnconfig.ini" > "$RUN/fnconfig.ini"

PNPC= PHTTP= PECHO= PTNFS= PCLIENT=
cleanup() {
    for pid in $PNPC $PHTTP $PECHO $PTNFS $PCLIENT; do
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    done
}
trap cleanup EXIT

if ss -ltn 2>/dev/null | grep -q ":${FUJINET_TCP##*:} "; then
    echo "run.sh: port ${FUJINET_TCP##*:} is taken; another fujinet-pc or rig is running" >&2
    exit 2
fi
(cd "$FNPC" && exec ./fujinet -u "http://$FNPC_WEB" -c "$RUN/fnconfig.ini" -s "$RUN/SD") \
    > "$OUT/fujinet.log" 2>&1 &
PNPC=$!
for _wait in $(seq 50); do
    ss -ltn 2>/dev/null | grep -q ":${FUJINET_TCP##*:} " && break
    sleep 0.1
done

if [ -n "$PRINTER" ]; then
    curl -s -o /dev/null --data-urlencode "printermodel1=$PRINTER" "http://$FNPC_WEB/config"
    curl -s -o /dev/null -X POST "http://$FNPC_WEB/printer/clear"   # it outlives fujinet-pc
fi

if [ -n "$TNFS" ]; then
    rm -rf "$OUT/tnfs"
    mkdir -p "$OUT/tnfs"
    for file in $TNFS; do
        cp "$CLIENTS/build/client/$file" "$OUT/tnfs/"
    done
    tnfsd -p "$TNFS_PORT" "$OUT/tnfs" > "$OUT/tnfsd.log" 2>&1 &
    PTNFS=$!
fi

if [ -n "$CLIENT" ]; then
    read -r client_port client_text <<< "$CLIENT"
    rm -f "$OUT/client.log"
    python3 -I "$HERE/tools/tcpclient.py" "$client_port" "$client_text" "$OUT/client.log" \
        "$TIMEOUT" > "$OUT/client.err" 2>&1 &
    PCLIENT=$!
fi

if [ -n "$ECHO" ]; then
    python3 -I "$HERE/tools/echod.py" "$ECHO_PORT" > "$OUT/echo.log" 2>&1 &
    PECHO=$!
fi

if [ -n "$HTTP" ]; then
    mkdir -p "$OUT/http"
    printf 'FUJINET ZX SPECTRUM FNTEST OK\r\n' > "$OUT/http/FNTEST.TXT"
    cp "$HERE"/emu/http/* "$OUT/http/"
    (cd "$OUT/http" && exec python3 -I -m http.server "$HTTP_PORT" --bind 127.0.0.1) \
        > "$OUT/http.log" 2>&1 &
    PHTTP=$!
fi

if [ -n "$SNAPCHECK" ]; then
    read -r snapfile snapkind <<< "$SNAPCHECK"
    rm -f "$RUN/SD/$snapfile"
fi
for file in $SD_FILES; do
    cp "$CLIENTS/build/client/$file" "$RUN/SD/zx/run/"
done
SLOTS=()
for entry in "${MOUNTS[@]}"; do
    read -r slot file <<< "$entry"
    mode=
    case $file in *:rw|*:ro) mode=${file##*:}; file=${file%:*} ;; esac
    if [ "${file#SD:}" != "$file" ]; then
        SLOTS+=("$slot=/${file#SD:}${mode:+:$mode}")
        continue
    fi
    src=$file
    [ -f "$src" ] || src=$CLIENTS/build/client/$file
    [ -f "$src" ] || { echo "run.sh: no image $file" >&2; exit 2; }
    cp "$src" "$RUN/SD/zx/run/$(basename "$src")"
    SLOTS+=("$slot=/zx/run/$(basename "$src")${mode:+:$mode}")
done
python3 -I "$HERE/../common/tools/fnmount.py" --clear --no-mount "${SLOTS[@]}" > "$OUT/slots.log"

ARGS=("$MODEL" -exp fujinet -rompath "$ROMS" -skip_gameinfo
      -autoboot_script "$HERE/emu/zxtext.lua"
      -cfg_directory "$OUT/cfg" -nvram_directory "$OUT/nvram")
[ -z "$RAM" ] || ARGS+=(-ram "$RAM")
if [ -n "$SHOW" ]; then
    ARGS+=(-window)
    TIMEOUT=$((TIMEOUT * 3))
elif [ -n "$ASYNC" ]; then
    ARGS+=(-video none -sound none)
    TIMEOUT=$((TIMEOUT * 3))
else
    ARGS+=(-video none -sound none -nothrottle)
fi
export FUJINET_ASYNC=${ASYNC:+1}
if [ -n "$SETTINGS" ]; then
    export FUJINET_SETTINGS=$SETTINGS FUJINET_SNFLASH=$OUT/snflash.bin
    rm -f "$FUJINET_SNFLASH"
fi
export ZX_STEPS=$STEPS ZX_FONTS=$CLIENTS/build/gen/font.bin ZX_KEEP=${KEEP:+1}
export ZX_FONTS42=$CLIENTS/build/gen/font42.bin
set +e
(cd "$MAME" && timeout "$TIMEOUT" ./zx "${ARGS[@]}") > "$OUT/mame.log" 2>&1
set -e
grep -E "^\||VERDICT" "$OUT/mame.log" | tail -n 26     # the last screen dump
grep -q "VERDICT PASS" "$OUT/mame.log"
if [ -n "$CLIENT" ] && ! grep -qF "$client_text" "$OUT/client.log" 2>/dev/null; then
    echo "run.sh: the client got back: $(cat "$OUT/client.log" 2>/dev/null)" >&2
    exit 1
fi
if [ -n "$SNAPCHECK" ]; then
    python3 -I "$HERE/tools/snapcheck.py" "$RUN/SD/$snapfile" "$snapkind" \
        "$CLIENTS/build/client/$snapkind.bin"
fi
if [ -n "$PRINTOUT" ]; then
    sleep 2.5                       # fujinet-pc holds /print while the printer is busy
    curl -s -o "$OUT/printout" "http://$FNPC_WEB/print"
    python3 -I "$HERE/tools/prncheck.py" --rom "$ROMS" --font "$CLIENTS/build/gen/font.bin" \
        "$OUT/printout" "$PRINTOUT"
fi
exit
}
