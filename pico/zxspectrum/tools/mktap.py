#!/usr/bin/env python3
"""mktap.py -- a .tap that LOAD "" runs: a BASIC loader (10 CLEAR a-1: LOAD ""CODE:
RANDOMIZE USR a) and the code block, or a BASIC program from a listing.

    mktap.py prog.bin prog.tap --at 24576 [--name PROG]
    mktap.py --basic prog.bas prog.tap [--name PROG]     runs from its first line
"""
import argparse
import os
import sys

sys.dont_write_bytecode = True                  # no __pycache__ in the tree
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import zxbasic  # noqa: E402


def block(flag, data):
    body = bytes([flag]) + data
    check = 0
    for byte in body:
        check ^= byte
    body += bytes([check])
    return len(body).to_bytes(2, "little") + body


def header(kind, name, length, param1, param2):
    return bytes([kind]) + name.ljust(10)[:10].encode() + length.to_bytes(2, "little") \
        + param1.to_bytes(2, "little") + param2.to_bytes(2, "little")


def number(value):
    """A literal as BASIC stores it: its digits, then 0E and the 5-byte small integer."""
    return str(value).encode() + bytes([0x0E, 0, 0]) + value.to_bytes(2, "little") + b"\0"


def loader(address):
    """10 CLEAR address-1: LOAD ""CODE: RANDOMIZE USR address, as a program's bytes."""
    clear, load, quote, code_kw, rand, usr = 0xFD, 0xEF, 0x22, 0xAF, 0xF9, 0xC0
    line = bytes([clear]) + number(address - 1) + b":" + bytes([load, quote, quote, code_kw]) \
        + b":" + bytes([rand, usr]) + number(address) + b"\r"
    return (10).to_bytes(2, "big") + len(line).to_bytes(2, "little") + line


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("binary", nargs="?")
    parser.add_argument("tap")
    parser.add_argument("--at", type=lambda text: int(text, 0), default=24576)
    parser.add_argument("--name", default="test")
    parser.add_argument("--basic")
    args = parser.parse_args()
    if args.basic:
        with open(args.basic) as handle:
            program = zxbasic.program(handle.read())
        first = int.from_bytes(program[:2], "big")
        tap = block(0x00, header(0, args.name, len(program), first, len(program)))
        tap += block(0xFF, program)
        open(args.tap, "wb").write(tap)
        return
    code = open(args.binary, "rb").read()
    program = loader(args.at)

    tap = block(0x00, header(0, args.name, len(program), 10, len(program)))
    tap += block(0xFF, program)
    tap += block(0x00, header(3, args.name, len(code), args.at, 32768))
    tap += block(0xFF, code)
    open(args.tap, "wb").write(tap)


if __name__ == "__main__":
    main()
