"""prncheck.py --rom ROMPATH [--font FILE] PRINTOUT CHECK -- run.sh's `; printout`. CHECK
'text "WORDS" ...': the printout holds every WORDS. 'bands "WORDS" ...': its Epson ESC K bands,
read back as 8x8 cells against the 48K ROM's font and FILE's, hold every WORDS on a row; that
is how a ZX Printer COPY is checked, as the card turns its dot rows into bands.
"""
import argparse
import os
import shlex
import sys
import zipfile



def add_glyphs(font, data):
    for code in range(len(data) // 8):
        font.setdefault(tuple(data[code * 8: code * 8 + 8]), chr(0x20 + code))


def rom_font(rompath):
    """The 48K ROM's 96 glyphs, as 8-byte tuples -> character."""
    for folder in rompath.split(";"):
        archive = os.path.join(os.path.expanduser(folder), "spectrum.zip")
        if os.path.exists(archive):
            with zipfile.ZipFile(archive) as zipped:
                rom = zipped.read("spectrum.rom")
            break
    else:
        sys.exit("prncheck.py: no spectrum.zip in " + rompath)
    font = {}
    add_glyphs(font, rom[0x3D00:0x4000])
    return font


def bands(data):
    """ESC K bands -> a list of 8-dot rows, each 256 dots wide (lists of 0/1)."""
    rows = []
    pos = 0
    while pos < len(data):
        if data[pos] == 0x1B and data[pos + 1:pos + 2] == b"K":
            count = data[pos + 2] | data[pos + 3] << 8
            cols = data[pos + 4: pos + 4 + count]
            for bit in range(8):
                rows.append([1 if col & (0x80 >> bit) else 0 for col in cols])
            pos += 4 + count
        elif data[pos] == 0x1B:
            pos += 3                            # ESC 3 n
        else:
            pos += 1
    return rows


def read_text(rows, font):
    """Each run of 8 rows from the top as a line of 8x8 cells."""
    lines = []
    for top in range(0, len(rows) - 7, 8):
        line = []
        width = min(len(row) for row in rows[top:top + 8])
        for col in range(0, width - 7, 8):
            glyph = tuple(sum(rows[top + row][col + bit] << (7 - bit) for bit in range(8))
                          for row in range(8))
            line.append(font.get(glyph, "?"))
        lines.append("".join(line))
    return lines


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--rom", required=True)
    parser.add_argument("--font")
    parser.add_argument("printout")
    parser.add_argument("check")
    args = parser.parse_args()
    kind, *words = shlex.split(args.check)
    with open(args.printout, "rb") as handle:
        data = handle.read()
    if kind == "text":
        shown = data.decode("latin-1")
        found = all(word in shown for word in words)
    elif kind == "bands":
        font = rom_font(args.rom)
        if args.font:
            with open(args.font, "rb") as handle:
                add_glyphs(font, handle.read())
        lines = read_text(bands(data), font)
        found = all(any(word in line for line in lines) for word in words)
        shown = "\n".join(lines)
    else:
        sys.exit("prncheck.py: unknown check " + kind)
    print("---- printout (%d bytes) ----" % len(data))
    print(shown[:2000])
    print("PRINTOUT %s %s" % ("PASS" if found else "FAIL", " / ".join(words)))
    sys.exit(0 if found else 1)


if __name__ == "__main__":
    main()
