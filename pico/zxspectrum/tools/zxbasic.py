"""zxbasic.py -- a BASIC listing tokenized as 48 BASIC keeps a program in memory. Keywords are
matched whole, longest first, in either case, but not inside a variable's name; a numeric
literal is followed by its hidden 5-byte form; strings, and the name after a % (one of the
card's statements, kept as letters as the editor keeps it), stay as typed.
"""

TOKENS = [
    "RND", "INKEY$", "PI", "FN", "POINT", "SCREEN$", "ATTR", "AT", "TAB", "VAL$", "CODE",
    "VAL", "LEN", "SIN", "COS", "TAN", "ASN", "ACS", "ATN", "LN", "EXP", "INT", "SQR",
    "SGN", "ABS", "PEEK", "IN", "USR", "STR$", "CHR$", "NOT", "BIN", "OR", "AND", "<=",
    ">=", "<>", "LINE", "THEN", "TO", "STEP", "DEF FN", "CAT", "FORMAT", "MOVE", "ERASE",
    "OPEN #", "CLOSE #", "MERGE", "VERIFY", "BEEP", "CIRCLE", "INK", "PAPER", "FLASH",
    "BRIGHT", "INVERSE", "OVER", "OUT", "LPRINT", "LLIST", "STOP", "READ", "DATA",
    "RESTORE", "NEW", "BORDER", "CONTINUE", "DIM", "REM", "FOR", "GO TO", "GO SUB",
    "INPUT", "LOAD", "LIST", "LET", "PAUSE", "NEXT", "POKE", "PRINT", "PLOT", "RUN",
    "SAVE", "RANDOMIZE", "IF", "CLS", "DRAW", "CLEAR", "RETURN", "COPY",
]
CODES = {word: 0xA5 + idx for idx, word in enumerate(TOKENS)}
BY_LENGTH = sorted(TOKENS, key=len, reverse=True)


def hidden(value):
    """A number's hidden form: 0E, then the small integer form or the floating point."""
    if value == int(value) and -65535 <= value <= 65535:
        whole = int(value)
        sign = 0xFF if whole < 0 else 0
        return bytes([0x0E, 0, sign]) + (whole & 0xFFFF).to_bytes(2, "little") + b"\0"
    if value == 0:
        return bytes(6)
    exponent, mantissa = 0, abs(value)
    while mantissa >= 1:
        mantissa /= 2
        exponent += 1
    while mantissa < 0.5:
        mantissa *= 2
        exponent -= 1
    bits = int(mantissa * (1 << 32) + 0.5) & 0x7FFFFFFF
    if value < 0:
        bits |= 0x80000000
    return bytes([0x0E, exponent + 128]) + bits.to_bytes(4, "big")


def is_word(char):
    return char.isalpha() or char == "$"


def tokenize(text):
    out = bytearray()
    pos = 0
    in_name = False                     # the last character was part of a variable's name
    while pos < len(text):
        char = text[pos]
        if char == '"':
            end = text.index('"', pos + 1)
            out += text[pos:end + 1].encode("latin-1")
            in_name = False
            pos = end + 1
            continue
        if char == "%":
            end = pos + 1
            while end < len(text) and text[end].isalpha():
                end += 1
            out += text[pos:end].encode("latin-1")
            in_name = False
            pos = end
            continue
        number = char.isdigit() or (char == "." and text[pos + 1:pos + 2].isdigit())
        if number and not in_name:
            end = pos
            while end < len(text) and (text[end].isdigit() or text[end] in ".eE"):
                end += 1
            literal = text[pos:end]
            out += literal.encode() + hidden(float(literal))
            pos = end
            continue
        for word in BY_LENGTH:
            if text[pos:pos + len(word)].upper() != word or (in_name and word[0].isalpha()):
                continue
            after = text[pos + len(word):pos + len(word) + 1]
            if word[-1].isalpha() and after and is_word(after):
                continue
            out.append(CODES[word])
            in_name = False
            pos += len(word)
            if word not in ("REM",):
                while text[pos:pos + 1] == " ":
                    pos += 1
            else:
                out += text[pos:].encode("latin-1")
                pos = len(text)
            break
        else:
            if char != " " or (out and out[-1] < 0xA5):
                out.append(ord(char))
            in_name = char.isalnum() or char == "$"
            pos += 1
    return bytes(out)


def program(listing):
    """Lines of 'NUMBER text' -> the program area's bytes."""
    out = bytearray()
    for line in listing.splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        number, _sep, text = line.partition(" ")
        body = tokenize(text) + b"\r"
        out += int(number).to_bytes(2, "big") + len(body).to_bytes(2, "little") + body
    return bytes(out)
