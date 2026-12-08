# lib/charset

Character-set conversion with Unicode as the common currency: decode with one charset, encode with another.

## How it fits
- A `Charset` decodes to and encodes from a codepoint; `Transcoder` pairs two of them and applies a `FALLBACK` policy (fail, transliterate, replace, skip) when the target cannot represent a character, in the manner of `iconv`.
- Transliteration reuses `fn_utf8_to_ascii()` from [lib/fntext/](../fntext/).
- A byte-oriented charset is a `TableCharset` over generated tables (single bytes, plus two-byte sequences where a charset needs them) plus one entry in the `charset_for()` registry; a new one needs no other code.

## Build
ESP: globbed into every target. PC: every `FUJINET_TARGET`, plus the `charset_tests` ctest.

## Notes
The mapping files in `tables/` are hand-maintained, seeded from `U8Char` (style64.org), the HTML printer and `fn_sanitize`; `charset_tables.*` are generated from them. Regenerate with `python3 lib/charset/tables/generate_tables.py` and commit the output.
