#!/usr/bin/env python3
"""checkequates.py -- a client's hand-copied equates must agree with its cart's header.

Each line of equates/<cart>.map names an equate in the client's copy and the
expression over pico/<cart>/firmware/include/fuji_mailbox.h (and what it
includes) that it copies, e.g. `FNRDATA = FN_R_DATA + 0x1000`; a name alone
copies the header's own. A line `include zx_card.h` reads one more header.
The copy may be C (#define), AS, zmac or asl (EQU), ca65 (=) or z88dk (defc).

Usage: checkequates.py <cart> <copy>
"""

import os
import re
import sys

PICO = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
MAPS = os.path.join(PICO, "common", "tools", "equates")
COMMON_INC = os.path.join(PICO, "common", "include")


def strip_c_comments(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def c_expr(expr):
    """A C integer expression as Python, or None."""
    expr = re.sub(r"\((?:volatile\s+)?(?:const\s+)?(?:unsigned\s+|signed\s+)?"
                  r"(?:char|short|int|long|u?int(?:8|16|32)_t)\s*\*?\s*\)", "", expr)
    expr = re.sub(r"\b(0[xX][0-9A-Fa-f]+|\d+)[uUlL]+\b", r"\1", expr)
    expr = re.sub(r"'(\\?.)'", lambda char: str(ord(char.group(1)[-1])), expr)
    expr = re.sub(r"(^|\()\s*\*", r"\1", expr.strip()).replace("/", "//")
    if not expr or '"' in expr:
        return None
    return expr


class Header:
    """The #defines and enum members of a header and the headers it includes."""

    def __init__(self, inc_dir):
        self.inc_dir = inc_dir
        self.raw = {}
        self.seen = set()

    def read(self, name):
        for inc_dir in (self.inc_dir, COMMON_INC):
            path = os.path.join(inc_dir, name)
            if os.path.exists(path):
                break
        else:
            raise FileNotFoundError(name)
        if path in self.seen:
            return
        self.seen.add(path)
        text = strip_c_comments(open(path).read())
        for line in text.splitlines():
            inc = re.match(r'\s*#\s*include\s+"([\w.]+)"', line)
            if inc:
                self.read(inc.group(1))
            define = re.match(r"\s*#\s*define\s+(\w+)\s+(.+)", line)
            if define:
                expr = c_expr(define.group(2))
                if expr is not None:
                    self.raw.setdefault(define.group(1), expr)
        for body in re.findall(r"\benum\b[^{;]*\{(.*?)\}", text, flags=re.S):
            last = "-1"
            for item in body.split(","):
                member = re.match(r"\s*(\w+)\s*(?:=\s*(.+?))?\s*$", item, flags=re.S)
                if not member:
                    continue
                expr = c_expr(member.group(2)) if member.group(2) else "(%s) + 1" % last
                self.raw.setdefault(member.group(1), expr)
                last = member.group(1)

    def value(self, expr, depth=0):
        names = {}
        for name in set(re.findall(r"\b[A-Za-z_]\w*\b", expr)):
            if name in self.raw and depth < 32:
                names[name] = self.value(self.raw[name], depth + 1)
        return int(eval(expr, {"__builtins__": {}}, names))


def asm_expr(expr):
    """An assembler expression as Python."""
    expr = re.sub(r"\$([0-9A-Fa-f]+)\b", r"0x\1", expr)
    expr = re.sub(r"\b([0-9][0-9A-Fa-f]*)[hH]\b", r"0x\1", expr)
    expr = re.sub(r"%([01]+)\b", r"0b\1", expr)
    expr = re.sub(r"'(.)'", lambda char: str(ord(char.group(1))), expr)
    return expr.replace("/", "//")


def copy_equates(path):
    """NAME -> value for every equate in the client's copy that evaluates."""
    text = open(path).read()
    if path.endswith(".h"):
        lines = [(match.group(1), c_expr(match.group(2)))
                 for match in re.finditer(r"^\s*#\s*define\s+(\w+)\s+(.+)$",
                                          strip_c_comments(text), flags=re.M)]
    else:
        lines = []
        for line in text.splitlines():
            line = line.split(";")[0]
            match = (re.match(r"\s*(?:defc|DEFC)\s+(\w+)\s*=\s*(.+)", line)
                     or re.match(r"([A-Za-z_]\w*):?\s+(?:EQU|equ|Equ)\s+(.+)", line)
                     or re.match(r"\s*([A-Za-z_]\w*)\s*:?=\s*(.+)", line))
            if match:
                lines.append((match.group(1), asm_expr(match.group(2))))
    defs = {}
    for name, expr in lines:
        if expr is None:
            continue
        try:
            defs[name] = int(eval(expr, {"__builtins__": {}}, dict(defs)))
        except Exception:
            pass
    return defs


def main():
    if len(sys.argv) != 3:
        print(__doc__.strip().splitlines()[-1], file=sys.stderr)
        return 2
    cart, copy = sys.argv[1], sys.argv[2]
    hdr = Header(os.path.join(PICO, cart, "firmware", "include"))
    hdr.read("fuji_mailbox.h")
    map_path = os.path.join(MAPS, cart + ".map")
    map_name = os.path.relpath(map_path, os.path.dirname(PICO))
    pairs = []
    for num, line in enumerate(open(map_path), 1):
        line = line.split("#")[0].strip()
        if line.startswith("include "):
            hdr.read(line.split()[1])
        elif line:
            name, sep, expr = (part.strip() for part in line.partition("="))
            pairs.append((num, name, expr or name))
    have = copy_equates(copy)
    bad = 0
    for num, name, expr in pairs:
        try:
            want = hdr.value(expr)
        except Exception as err:
            print("checkequates: %s:%d: %s: %s" % (map_name, num, expr, err), file=sys.stderr)
            bad += 1
            continue
        got = have.get(name)
        if got != want:
            print("checkequates: %s is %s in %s, %#x by %s:%d (%s)" %
                  (name, "missing" if got is None else hex(got), copy, want, map_name, num,
                   expr), file=sys.stderr)
            bad += 1
    if bad:
        return 1
    print("checkequates: %s agrees with pico/%s (%d names)" % (copy, cart, len(pairs)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
