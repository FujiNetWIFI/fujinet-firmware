# lib/fntext

Text handling shared by the N: device: the query-parameter byte, the sanitizing that turns web text
into something an 8-bit host can print, and conversion of UTF-8 to a platform's text encoding.

## How it fits
- `NDevice` validates the query parameter with `fn_query_param_is_valid`; [lib/fnjson/](../fnjson/),
  [lib/fnxml/](../fnxml/) and [lib/fnhtml/](../fnhtml/) interpret the same byte and post-process
  their results with the sanitizer.
- `NET_TRANSFORM`'s text mode calls `fn_unicode_to_encoding`.
- The SIO, DriveWire and RS232 buses' `unicodeTextToNative` call `fn_mixed_to_native`.
- No parser or protocol dependency, so `tests/FnSanitizeTests.cpp` and `tests/FnEncodingTests.cpp`
  link it on their own.

## Build
ESP: globbed into every target. PC: every `FUJINET_TARGET`, plus the `fn_sanitize_tests`,
`fn_encoding_tests` and `nquery_output_mode_tests` ctests.

## Notes
Written without exceptions or `std::regex`, with const tables, so it fits the ESP firmware constraints.
The `fn_encoding_tables.cpp` tables are generated from Rebecca Bettencourt's Unicode mappings
(L2/19-025, and L2/21-235 for MSX) and, for CP437, Microsoft's mapping published by Unicode; the
generated file says which mapping each table came from.
