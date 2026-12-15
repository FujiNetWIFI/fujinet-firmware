"""snapcheck.py SNAPSHOT KIND [BIN] -- run.sh's `; snapcheck` on a .sna the NMI menu saved:
nmitest, a 48K one of BIN (its registers and IM 1, its code at 8000h, PC on the stack in it);
bank128, a 128K one (7FFD 17h, bank 7 in the 48K part, each other bank b holding b * 11h).
"""
import sys


def word(data, pos):
    return data[pos] | data[pos + 1] << 8


def check(cond, what, failures):
    if not cond:
        failures.append(what)


def main():
    path, kind = sys.argv[1], sys.argv[2]
    with open(path, "rb") as handle:
        data = handle.read()
    failures = []
    head, ram = data[:27], data[27:27 + 0xC000]
    if kind == "nmitest":
        code = open(sys.argv[3], "rb").read() if len(sys.argv) > 3 else b""
        check(len(data) == 27 + 0xC000, "size %d" % len(data), failures)
        check(word(head, 1) == 0x3333, "HL' %04X" % word(head, 1), failures)
        check(word(head, 3) == 0x2222, "DE' %04X" % word(head, 3), failures)
        check(word(head, 5) == 0x1111, "BC' %04X" % word(head, 5), failures)
        check(word(head, 15) == 0x5C3A, "IY %04X" % word(head, 15), failures)
        check(word(head, 17) == 0x1357, "IX %04X" % word(head, 17), failures)
        check(head[25] == 1, "IM %d" % head[25], failures)
        check(code and ram[0x4000:0x4000 + len(code)][:64] == code[:64], "code at 8000h", failures)
        # PC is in the program with interrupts on, or in the ROM's interrupt routine (its
        # IFF2 off) with the program's return a few words up the stack.
        stack = word(head, 23)
        words = [word(ram, stack - 0x4000 + 2 * idx) for idx in range(12)] \
            if 0x4000 <= stack < 0xFFF0 else [0]
        inside = [0x8000 <= addr < 0x8000 + max(len(code), 1) for addr in words]
        if words[0] < 0x4000:
            check(any(inside[1:]), "no return into the program", failures)
        else:
            check(inside[0], "PC %04X" % words[0], failures)
            check(head[19] & 4, "IFF2 off", failures)
    elif kind == "bank128":
        check(len(data) == 131103, "size %d" % len(data), failures)
        extra = data[27 + 0xC000:]
        check(extra[2] == 0x17, "7FFD %02X" % extra[2], failures)
        check(ram[0x8000] == 0x77 and ram[0xBFFF] == 0x77, "bank 7 at C000h", failures)
        for idx, bank in enumerate((0, 1, 3, 4, 6)):
            page = extra[4 + idx * 0x4000: 4 + (idx + 1) * 0x4000]
            check(page[:1] == bytes([bank * 0x11]) and page[-1:] == bytes([bank * 0x11]),
                  "bank %d" % bank, failures)
    else:
        sys.exit("snapcheck.py: unknown kind " + kind)
    print("SNAPCHECK %s %s" % ("FAIL" if failures else "PASS", ", ".join(failures)))
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
