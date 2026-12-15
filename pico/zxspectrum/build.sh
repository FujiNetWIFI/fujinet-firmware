#!/usr/bin/env bash
# build.sh -- the FujiNet ROM into build/rom/fujizx.bin, and the test programs into
# build/client: 16K cartridges (.rom), programs %aload puts in RAM (.bin), and tapes (.tap)
# for SpectraNet to load over TNFS.
# Needs z88dk.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
Z88DK=${Z88DK:-$HOME/Workspace/z88dk}
ASM=$Z88DK/bin/z88dk-z80asm
GEN=$HERE/build/gen
CLIENT=$HERE/build/client
mkdir -p "$GEN" "$HERE/build/rom" "$CLIENT"
INC=(-I"$HERE/rom" -I"$HERE/client" -I"$GEN")

tool() { python3 -I "$HERE/tools/$1.py" "${@:2}"; }

# client NAME: client/NAME.asm assembled to build/client/NAME.bin
client() {
    "$ASM" -b "${INC[@]}" -O"$CLIENT" -o"$CLIENT/$1.bin" "$HERE/client/$1.asm"
}

tool mkfont "$HERE/rom/font.txt" "$GEN/font.inc" "$GEN/font.bin"
tool snfont "$HERE/../roms/spectranet.bin" "$GEN/font42.bin"
tool mkpattern "$GEN/pattern.inc" 4096

# The ROM: three 4K pages, a SECTION each.
"$ASM" -b "${INC[@]}" -O"$HERE/build/rom" -o"$HERE/build/rom/fujizx.bin" "$HERE/rom/fujizx.asm"
cat "$HERE/build/rom/fujizx_page"{0,1,2}.bin > "$HERE/build/rom/fujizx.bin"

# Cartridges, which the card serves as the Spectrum's ROM.
for prog in fnhello fntest pagetest joytest; do
    client "$prog"
    tool mkcart "$CLIENT/$prog.bin" "$CLIENT/$prog.rom"
done

# Programs in RAM, at 8000h.
for prog in prntest nmitest bank128; do
    client "$prog"
done

# Tapes SpectraNet loads over TNFS: a program at 6000h, and a BASIC one.
client taptest
tool mktap "$CLIENT/taptest.bin" "$CLIENT/taptest.tap" --at 24576 --name taptest
tool mktap --basic "$HERE/client/sndetect.bas" "$CLIENT/sndetect.tap" --name sndetect
rm -rf "$HERE"/build/rom/*.o "$CLIENT"/*.o "$HERE"/build/rom/home "$CLIENT"/home
